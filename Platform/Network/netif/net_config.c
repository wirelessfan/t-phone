/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : net_config.c
Description : NAT and firewall configuration persistence.
History:
***************************************************************************/

#include "net_config.h"
#include "nat.h"
#include "nat_firewall.h"
#include "u560_netif.h"
#include "u560_netmgr.h"
#include "nand_lfs_port.h"
#include "lfs.h"

#include "FreeRTOS.h"
#include "task.h"
#include "lwip/tcpip.h"
#include "lwip/netif.h"
#include "lwip/etharp.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NET_CONFIG_DIR     "/net"
#define NET_NAT_CFG_PATH   "/net/nat.cfg"
#define NET_FIREWALL_CFG_PATH "/net/firewall.cfg"
#define NET_FIREWALL_TMP_PATH "/net/firewall.tmp"
#define NET_FIREWALL_FILE_MAGIC 0x46434657u
#define NET_FIREWALL_FILE_VERSION 1u
#define NET_FIREWALL_SAVE_TASK_STACK 1024u
#define NET_FIREWALL_SAVE_TASK_PRIORITY (tskIDLE_PRIORITY + 1u)
#define NET_FIREWALL_SAVE_EVENT    0x01u
#define NET_FIREWALL_NAT_LOAD_EVENT 0x02u

extern int io_printf(const char *fmt, ...);

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t config_size;
    uint32_t config_crc32;
    nat_firewall_config_t config;
} net_firewall_file_t;

static TaskHandle_t s_net_firewall_save_task;

static int net_config_ensure_dir(void)
{
    int err;

    if (!g_lfs_data_mounted) return -1;
    err = lfs_mkdir(&g_lfs_data, NET_CONFIG_DIR);
    if (err != LFS_ERR_OK && err != LFS_ERR_EXIST) return -1;
    return 0;
}

static const char *net_protocol_to_str(uint8_t protocol)
{
    switch (protocol) {
    case IP_PROTO_TCP:  return "tcp";
    case IP_PROTO_UDP:  return "udp";
    case IP_PROTO_ICMP: return "icmp";
    default:            return "?";
    }
}

static in_addr_t net_config_parse_ip4(const char *str)
{
    unsigned int a, b, c, d;
    if (str == NULL) return 0;
    if (sscanf(str, "%u.%u.%u.%u", &a, &b, &c, &d) == 4) {
        return (in_addr_t)((a & 0xFF) | ((b & 0xFF) << 8) |
                           ((c & 0xFF) << 16) | ((d & 0xFF) << 24));
    }
    return 0;
}

struct net_nat_save_ctx {
    lfs_file_t *file;
    int count;
};

static void net_config_nat_save_cb(ipv4_nat_entry_t *entry, void *arg)
{
    struct net_nat_save_ctx *ctx = (struct net_nat_save_ctx *)arg;
    char line[128];

    if (!entry->is_static) return;

    snprintf(line, sizeof(line), "%s %u %u.%u.%u.%u %u\n",
             net_protocol_to_str(entry->protocol),
             (unsigned)PP_NTOHS(entry->external_port),
             (unsigned)(entry->local_ip & 0xFF),
             (unsigned)((entry->local_ip >> 8) & 0xFF),
             (unsigned)((entry->local_ip >> 16) & 0xFF),
             (unsigned)((entry->local_ip >> 24) & 0xFF),
             (unsigned)PP_NTOHS(entry->local_port));

    (void)lfs_file_write(&g_lfs_data, ctx->file, line, strlen(line));
    ctx->count++;
}

int net_config_nat_save(void)
{
    lfs_file_t file;
    struct net_nat_save_ctx ctx;
    int ret;

    if (!g_lfs_data_mounted) return -1;
    if (net_config_ensure_dir() != 0) return -1;

    if (lfs_file_open(&g_lfs_data, &file, NET_NAT_CFG_PATH,
                      LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) != LFS_ERR_OK) {
        return -1;
    }

    ctx.file = &file;
    ctx.count = 0;

    LOCK_TCPIP_CORE();
    ipv4_nat_entry_foreach(net_config_nat_save_cb, &ctx);
    UNLOCK_TCPIP_CORE();

    ret = lfs_file_close(&g_lfs_data, &file);
    if (ret != LFS_ERR_OK) return -1;

    io_printf("[net_config] saved %d NAT rules\r\n", ctx.count);
    return 0;
}

int net_config_nat_load(void)
{
    lfs_file_t file;
    lfs_ssize_t read_len;
    char *buffer;
    char *cursor;
    struct netif *netif;
    in_addr_t external_ip;
    int count = 0;

    if (!g_lfs_data_mounted) return -1;
    if (net_config_ensure_dir() != 0) return -1;

    if (lfs_file_open(&g_lfs_data, &file, NET_NAT_CFG_PATH, LFS_O_RDONLY) != LFS_ERR_OK) {
        return 0;
    }

    buffer = (char *)pvPortMalloc(4096);
    if (buffer == NULL) {
        (void)lfs_file_close(&g_lfs_data, &file);
        return -1;
    }

    memset(buffer, 0, 4096);
    read_len = lfs_file_read(&g_lfs_data, &file, buffer, 4095);
    (void)lfs_file_close(&g_lfs_data, &file);

    if (read_len <= 0) {
        vPortFree(buffer);
        return 0;
    }

    netif = u560_netmgr_get_default_netif();
    if (netif == NULL) {
        vPortFree(buffer);
        io_printf("[net_config] network not ready, skip NAT load\r\n");
        return -1;
    }
    external_ip = IPV4_NETIF_IP_ADDR(netif);

    cursor = buffer;
    while (*cursor != '\0') {
        char proto_str[8];
        unsigned ext_port_val;
        char local_ip_str[32];
        unsigned local_port_val;
        uint8_t protocol;
        uint16_t external_port;
        in_addr_t local_ip;
        uint16_t local_port;
        ipv4_nat_entry_t *entry;
        int parsed;

        while (*cursor == '\r' || *cursor == '\n') cursor++;
        if (*cursor == '\0') break;

        parsed = sscanf(cursor, "%7s %u %31s %u",
                        proto_str, &ext_port_val, local_ip_str, &local_port_val);
        if (parsed != 4) {
            io_printf("[net_config] skip invalid NAT line\r\n");
            while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
            continue;
        }

        if (strcmp(proto_str, "tcp") == 0) {
            protocol = IP_PROTO_TCP;
        } else if (strcmp(proto_str, "udp") == 0) {
            protocol = IP_PROTO_UDP;
        } else if (strcmp(proto_str, "icmp") == 0) {
            protocol = IP_PROTO_ICMP;
        } else {
            io_printf("[net_config] unknown protocol: %s\r\n", proto_str);
            while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
            continue;
        }

        external_port = PP_HTONS((uint16_t)ext_port_val);
        if (external_port == 0) {
            io_printf("[net_config] invalid NAT port\r\n");
            while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
            continue;
        }

        local_ip = net_config_parse_ip4(local_ip_str);
        if (local_ip == 0) {
            io_printf("[net_config] invalid NAT IP: %s\r\n", local_ip_str);
            while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
            continue;
        }

        local_port = PP_HTONS((uint16_t)local_port_val);
        if (local_port == 0) {
            io_printf("[net_config] invalid NAT local port\r\n");
            while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
            continue;
        }

        if (nat_firewall_external_port_reserved(protocol,
                                                PP_NTOHS(external_port))) {
            io_printf("[net_config] NAT port reserved by firewall\r\n");
            while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
            continue;
        }

        LOCK_TCPIP_CORE();
        if (!ipv4_nat_static_entry_can_create()) {
            UNLOCK_TCPIP_CORE();
            io_printf("[net_config] NAT static entry limit reached\r\n");
            break;
        }
        entry = ipv4_nat_entry_create(protocol, external_ip, external_port,
                                      local_ip, local_port, 0, 0);
        if (entry != NULL) {
            entry->is_static = true;
            ipv4_nat_static_entry_acquire();
            count++;
        }
        UNLOCK_TCPIP_CORE();

        while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') cursor++;
    }

    vPortFree(buffer);

    if (count > 0) {
        io_printf("[net_config] loaded %d NAT rules from file\r\n", count);
    }
    return 0;
}

static uint32_t net_config_crc32(const void *data, size_t size)
{
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t crc = 0xffffffffu;
    size_t index;
    uint32_t bit;

    for (index = 0u; index < size; index++) {
        crc ^= bytes[index];
        for (bit = 0u; bit < 8u; bit++) {
            crc = (crc >> 1) ^ (0xedb88320u &
                  (uint32_t)-(int32_t)(crc & 1u));
        }
    }

    return ~crc;
}

static int net_config_firewall_target_is_lan_host(uint32_t target,
                                                   int caller_holds_core_lock)
{
    struct netif *lan = caller_holds_core_lock ? &g_br_lan_netif :
                         u560_netmgr_get_lan_netif();
    uint32_t lan_ip;
    uint32_t mask;
    uint32_t network;
    uint32_t broadcast;

    if (lan == NULL) return 0;
    lan_ip = ip4_addr_get_u32(netif_ip4_addr(lan));
    mask = ip4_addr_get_u32(netif_ip4_netmask(lan));
    if (lan_ip == 0u || mask == 0u) return 0;

    network = lan_ip & mask;
    broadcast = network | ~mask;
    return (target & mask) == network && target != network &&
           target != broadcast && target != lan_ip;
}

static int net_config_firewall_validate_internal(
    const nat_firewall_config_t *config, int caller_holds_core_lock)
{
    uint32_t index;

    if (nat_firewall_config_validate(config) != 0) return -1;

    if (config->mapping_enabled != 0u) {
        for (index = 0u; index < config->mapping_count; index++) {
            if (!net_config_firewall_target_is_lan_host(
                    config->mapping_rules[index].destination_ip,
                    caller_holds_core_lock)) return -1;
        }
    }
    if (config->forward_enabled != 0u) {
        for (index = 0u; index < config->forward_count; index++) {
            if (!net_config_firewall_target_is_lan_host(
                    config->forward_rules[index].destination_ip,
                    caller_holds_core_lock)) return -1;
        }
    }
    if (config->dmz_enabled != 0u &&
        !net_config_firewall_target_is_lan_host(config->dmz_ip,
                                                caller_holds_core_lock)) return -1;

    return 0;
}

int net_config_firewall_validate(const nat_firewall_config_t *config)
{
    return net_config_firewall_validate_internal(config, 0);
}

int net_config_firewall_validate_nolock(const nat_firewall_config_t *config)
{
    return net_config_firewall_validate_internal(config, 1);
}

static void net_config_firewall_normalize(nat_firewall_config_t *config)
{
    uint32_t index;

    memset(config->reserved, 0, sizeof(config->reserved));
    for (index = 0u; index < config->mapping_count; index++) {
        memset(config->mapping_rules[index].reserved, 0,
               sizeof(config->mapping_rules[index].reserved));
    }
    for (index = 0u; index < config->forward_count; index++) {
        memset(config->forward_rules[index].reserved, 0,
               sizeof(config->forward_rules[index].reserved));
    }
    memset(&config->filter_rules[config->filter_count], 0,
           (NAT_FIREWALL_RULE_MAX - config->filter_count) *
           sizeof(config->filter_rules[0]));
    memset(&config->mapping_rules[config->mapping_count], 0,
           (NAT_FIREWALL_RULE_MAX - config->mapping_count) *
           sizeof(config->mapping_rules[0]));
    memset(&config->forward_rules[config->forward_count], 0,
           (NAT_FIREWALL_RULE_MAX - config->forward_count) *
           sizeof(config->forward_rules[0]));
}

static int net_config_firewall_save(void)
{
    lfs_file_t file;
    net_firewall_file_t *record;
    lfs_ssize_t written;
    int close_ret;
    int sync_ret = LFS_ERR_IO;
    int rename_ret;

    if (!g_lfs_data_mounted || net_config_ensure_dir() != 0) return -1;

    record = (net_firewall_file_t *)pvPortMalloc(sizeof(*record));
    if (record == NULL) return -1;

    memset(record, 0, sizeof(*record));
    record->magic = NET_FIREWALL_FILE_MAGIC;
    record->version = NET_FIREWALL_FILE_VERSION;
    record->config_size = (uint16_t)sizeof(record->config);
    nat_firewall_config_get(&record->config);
    net_config_firewall_normalize(&record->config);
    record->config_crc32 = net_config_crc32(&record->config,
                                             sizeof(record->config));

    (void)lfs_remove(&g_lfs_data, NET_FIREWALL_TMP_PATH);
    if (lfs_file_open(&g_lfs_data, &file, NET_FIREWALL_TMP_PATH,
                      LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) != LFS_ERR_OK) {
        vPortFree(record);
        return -1;
    }

    written = lfs_file_write(&g_lfs_data, &file, record, sizeof(*record));
    if (written == (lfs_ssize_t)sizeof(*record)) {
        sync_ret = lfs_file_sync(&g_lfs_data, &file);
    }
    close_ret = lfs_file_close(&g_lfs_data, &file);
    vPortFree(record);
    if (written != (lfs_ssize_t)sizeof(*record) ||
        sync_ret != LFS_ERR_OK || close_ret != LFS_ERR_OK) {
        (void)lfs_remove(&g_lfs_data, NET_FIREWALL_TMP_PATH);
        return -1;
    }

    rename_ret = lfs_rename(&g_lfs_data, NET_FIREWALL_TMP_PATH,
                            NET_FIREWALL_CFG_PATH);
    if (rename_ret != LFS_ERR_OK) {
        (void)lfs_remove(&g_lfs_data, NET_FIREWALL_TMP_PATH);
        return -1;
    }
    return 0;
}

static void net_config_firewall_save_task(void *arg)
{
    uint32_t events;

    (void)arg;

    for (;;) {
        (void)xTaskNotifyWait(0u, 0xffffffffu, &events, portMAX_DELAY);
        if ((events & NET_FIREWALL_NAT_LOAD_EVENT) != 0u) {
            (void)net_config_nat_load();
        }
        if ((events & NET_FIREWALL_SAVE_EVENT) != 0u) {
            if (net_config_firewall_save() != 0) {
                io_printf("[net_config] firewall config save failed\r\n");
            }
        }
    }
}

int net_config_firewall_save_async(int reload_nat)
{
    uint32_t events = NET_FIREWALL_SAVE_EVENT;

    if (s_net_firewall_save_task == NULL) {
        if (xTaskCreate(net_config_firewall_save_task, "fw_save",
                        NET_FIREWALL_SAVE_TASK_STACK, NULL,
                        NET_FIREWALL_SAVE_TASK_PRIORITY,
                        &s_net_firewall_save_task) != pdPASS) {
            s_net_firewall_save_task = NULL;
            return -1;
        }
    }

    if (reload_nat != 0) events |= NET_FIREWALL_NAT_LOAD_EVENT;
    return xTaskNotify(s_net_firewall_save_task, events, eSetBits) == pdPASS ?
           0 : -1;
}

static int net_config_firewall_restore_defaults(void)
{
    nat_firewall_config_t *config;
    int apply_ret;

    config = (nat_firewall_config_t *)pvPortMalloc(sizeof(*config));
    if (config == NULL) return -1;
    nat_firewall_config_defaults(config);
    if (net_config_firewall_validate(config) == 0) {
        apply_ret = nat_firewall_config_apply(config);
    } else {
        apply_ret = -1;
    }
    vPortFree(config);
    return apply_ret;
}

int net_config_firewall_load(void)
{
    lfs_file_t file;
    net_firewall_file_t *record;
    lfs_ssize_t read_len;
    lfs_soff_t file_size;
    int close_ret;
    int valid;
    int ret;

    if (!g_lfs_data_mounted || net_config_ensure_dir() != 0) {
        return net_config_firewall_restore_defaults();
    }

    record = (net_firewall_file_t *)pvPortMalloc(sizeof(*record));
    if (record == NULL) return net_config_firewall_restore_defaults();

    if (lfs_file_open(&g_lfs_data, &file, NET_FIREWALL_CFG_PATH,
                      LFS_O_RDONLY) != LFS_ERR_OK) {
        vPortFree(record);
        io_printf("[net_config] firewall config missing, using defaults\r\n");
        return net_config_firewall_restore_defaults();
    }

    file_size = lfs_file_size(&g_lfs_data, &file);
    read_len = lfs_file_read(&g_lfs_data, &file, record, sizeof(*record));
    close_ret = lfs_file_close(&g_lfs_data, &file);
    valid = file_size == (lfs_soff_t)sizeof(*record) &&
            read_len == (lfs_ssize_t)sizeof(*record) &&
            close_ret == LFS_ERR_OK &&
            record->magic == NET_FIREWALL_FILE_MAGIC &&
            record->version == NET_FIREWALL_FILE_VERSION &&
            record->config_size == (uint16_t)sizeof(record->config) &&
            record->config_crc32 == net_config_crc32(&record->config,
                                                      sizeof(record->config)) &&
            net_config_firewall_validate(&record->config) == 0;
    if (!valid) {
        vPortFree(record);
        io_printf("[net_config] invalid firewall config, using defaults\r\n");
        return net_config_firewall_restore_defaults();
    }

    ret = nat_firewall_config_apply(&record->config);
    vPortFree(record);
    if (ret == 0) {
        io_printf("[net_config] firewall config loaded\r\n");
    }
    return ret;
}

int nat_firewall_mac_resolve(uint32_t local_ip, uint8_t mac[6])
{
    struct netif *lan;
    ip4_addr_t ip;
    const ip4_addr_t *cached_ip;
    struct eth_addr *eth;

    if (mac == NULL) return -1;
    lan = &g_br_lan_netif;

    ip.addr = local_ip;
    if (etharp_find_addr(lan, &ip, &eth, &cached_ip) < 0 || eth == NULL) {
        return -1;
    }

    memcpy(mac, eth->addr, 6u);
    return 0;
}
