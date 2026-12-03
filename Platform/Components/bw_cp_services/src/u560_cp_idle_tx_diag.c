/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_idle_tx_diag.c
Description : CP idle transmit diagnostics.
History:
***************************************************************************/

#include "u560_cp_idle_tx_diag.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "mem_share.h"
#include "u560_vsleep_profile.h"
#include "virtio_netif.h"

/* CP public RRC ABI.  Override these definitions from the build if the CP
 * branch uses different enum values.  The current CP declaration is:
 * NONE=0, NR_IDLE=1, NR_CONN=2, LTE_IDLE=3, LTE_CONN=4. */
#ifndef U560_CP_RRC_STATE_NR_IDLE
#define U560_CP_RRC_STATE_NR_IDLE  1
#endif
#ifndef U560_CP_RRC_STATE_LTE_IDLE
#define U560_CP_RRC_STATE_LTE_IDLE 3
#endif

#define U560_CP_IDLE_TX_RECORD_COUNT 16U
#define U560_CP_IDLE_TX_SHOW_COUNT   6U

#define U560_ETH_TYPE_IPV4 0x0800U
#define U560_ETH_TYPE_IPV6 0x86DDU
#define U560_ETH_TYPE_VLAN 0x8100U
#define U560_ETH_TYPE_QINQ 0x88A8U
#define U560_ETH_TYPE_VLAN_9100 0x9100U

#define U560_IP_PROTO_TCP 6U
#define U560_IP_PROTO_UDP 17U

#define U560_CP_IDLE_TX_F_PORTS_VALID 0x01U
#define U560_CP_IDLE_TX_F_FRAGMENT    0x02U

typedef struct
{
    uint32_t tick;
    uint32_t cp_rrc_state;
    uint16_t frame_len;
    uint16_t eth_type;
    uint16_t src_port;
    uint16_t dst_port;
    uint8_t ip_version;
    uint8_t ip_proto;
    uint8_t flags;
    uint8_t src_addr[16];
    uint8_t dst_addr[16];
} u560_cp_idle_tx_record_t;

typedef struct
{
    volatile uint32_t seen;
    volatile uint32_t recorded;
    volatile uint32_t parse_fail;
    volatile uint32_t write_index;
    u560_cp_idle_tx_record_t records[U560_CP_IDLE_TX_RECORD_COUNT];
} u560_cp_idle_tx_diag_state_t;

static u560_cp_idle_tx_diag_state_t g_u560_cp_idle_tx_diag;
static volatile uint32_t g_u560_cp_idle_tx_diag_registered;

static uint16_t u560_cp_idle_tx_load_be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static int u560_cp_idle_tx_rrc_is_idle(uint32_t *state)
{
    volatile const chip_common_mem_share_ctl_t *share;
    uint32_t value;

    share = (volatile const chip_common_mem_share_ctl_t *)getChipCommonMemShrCtrl();
    value = (uint32_t)share->extent_vec[CHIP_EXTENT_CP_RRC_STATE_INDEX];
    if (state != NULL)
    {
        *state = value;
    }

    return ((value == (uint32_t)U560_CP_RRC_STATE_NR_IDLE) ||
            (value == (uint32_t)U560_CP_RRC_STATE_LTE_IDLE)) ? 1 : 0;
}

static int u560_cp_idle_tx_parse_ip(const uint8_t *frame,
                                    uint16_t frame_len,
                                    uint16_t eth_type,
                                    uint16_t offset,
                                    u560_cp_idle_tx_record_t *record)
{
    const uint8_t *ip;
    uint16_t ip_len;
    uint16_t l4_offset;
    uint8_t next_header;

    if ((frame == NULL) || (record == NULL) || (offset >= frame_len))
    {
        return -1;
    }

    ip = frame + offset;
    ip_len = (uint16_t)(frame_len - offset);
    record->eth_type = eth_type;

    if (eth_type == U560_ETH_TYPE_IPV4)
    {
        uint16_t ihl;
        uint16_t fragment_offset;

        if ((ip_len < 20U) || ((ip[0] >> 4) != 4U))
        {
            return -1;
        }
        ihl = (uint16_t)((ip[0] & 0x0FU) * 4U);
        if ((ihl < 20U) || (ihl > ip_len))
        {
            return -1;
        }
        record->ip_version = 4U;
        record->ip_proto = ip[9];
        memcpy(record->src_addr + 12U, ip + 12U, 4U);
        memcpy(record->dst_addr + 12U, ip + 16U, 4U);
        fragment_offset = (uint16_t)(u560_cp_idle_tx_load_be16(ip + 6U) & 0x1FFFU);
        if (fragment_offset != 0U)
        {
            record->flags |= U560_CP_IDLE_TX_F_FRAGMENT;
            return 0;
        }
        l4_offset = (uint16_t)(offset + ihl);
    }
    else if (eth_type == U560_ETH_TYPE_IPV6)
    {
        uint16_t remaining;

        if ((ip_len < 40U) || ((ip[0] >> 4) != 6U))
        {
            return -1;
        }
        record->ip_version = 6U;
        memcpy(record->src_addr, ip + 8U, 16U);
        memcpy(record->dst_addr, ip + 24U, 16U);
        next_header = ip[6];
        l4_offset = (uint16_t)(offset + 40U);
        remaining = (uint16_t)(frame_len - l4_offset);

        while ((next_header == 0U) || (next_header == 43U) ||
               (next_header == 44U) || (next_header == 51U) || (next_header == 60U))
        {
            uint16_t extension_len;

            if (remaining < 2U)
            {
                return -1;
            }
            if (next_header == 44U)
            {
                if (remaining < 8U)
                {
                    return -1;
                }
                if ((u560_cp_idle_tx_load_be16(frame + l4_offset + 2U) & 0xFFF8U) != 0U)
                {
                    record->flags |= U560_CP_IDLE_TX_F_FRAGMENT;
                    return 0;
                }
                extension_len = 8U;
            }
            else if (next_header == 51U)
            {
                extension_len = (uint16_t)((frame[l4_offset + 1U] + 2U) * 4U);
            }
            else
            {
                extension_len = (uint16_t)((frame[l4_offset + 1U] + 1U) * 8U);
            }
            if ((extension_len > remaining) || (extension_len < 2U))
            {
                return -1;
            }
            next_header = frame[l4_offset];
            l4_offset = (uint16_t)(l4_offset + extension_len);
            remaining = (uint16_t)(remaining - extension_len);
        }
        record->ip_proto = next_header;
    }
    else
    {
        return 0;
    }

    if (((record->ip_proto == U560_IP_PROTO_TCP) ||
         (record->ip_proto == U560_IP_PROTO_UDP)) &&
        ((uint32_t)l4_offset + 4U <= frame_len))
    {
        record->src_port = u560_cp_idle_tx_load_be16(frame + l4_offset);
        record->dst_port = u560_cp_idle_tx_load_be16(frame + l4_offset + 2U);
        record->flags |= U560_CP_IDLE_TX_F_PORTS_VALID;
    }
    return 0;
}

static void u560_cp_idle_tx_hook(struct netif *netif,
                                 const uint8_t *frame,
                                 uint16_t frame_len,
                                 void *arg)
{
    u560_cp_idle_tx_record_t record;
    uint16_t eth_type;
    uint16_t offset = 14U;
    uint32_t state;
    uint32_t write_index;

    (void)netif;
    (void)arg;
    if ((frame == NULL) || (frame_len < 14U))
    {
        return;
    }

    if (!u560_cp_idle_tx_rrc_is_idle(&state))
    {
        u560_vsleep_profile_note_ap2cp_message(U560_VSLEEP_MSG_ID_VIRTIO_DATA,
                                               (uint32_t)frame_len,
                                               state);
        return;
    }

    u560_vsleep_profile_note_ap2cp_message(U560_VSLEEP_MSG_ID_VIRTIO_DATA,
                                           (uint32_t)frame_len,
                                           state);

    g_u560_cp_idle_tx_diag.seen++;
    memset(&record, 0, sizeof(record));
    record.tick = (uint32_t)xTaskGetTickCount();
    record.cp_rrc_state = state;
    record.frame_len = frame_len;
    eth_type = u560_cp_idle_tx_load_be16(frame + 12U);
    while ((eth_type == U560_ETH_TYPE_VLAN) || (eth_type == U560_ETH_TYPE_QINQ) ||
           (eth_type == U560_ETH_TYPE_VLAN_9100))
    {
        if ((uint32_t)offset + 4U > frame_len)
        {
            g_u560_cp_idle_tx_diag.parse_fail++;
            return;
        }
        eth_type = u560_cp_idle_tx_load_be16(frame + offset + 2U);
        offset = (uint16_t)(offset + 4U);
    }

    if (u560_cp_idle_tx_parse_ip(frame, frame_len, eth_type, offset, &record) != 0)
    {
        g_u560_cp_idle_tx_diag.parse_fail++;
        return;
    }

    write_index = g_u560_cp_idle_tx_diag.write_index++;
    g_u560_cp_idle_tx_diag.records[write_index % U560_CP_IDLE_TX_RECORD_COUNT] = record;
    g_u560_cp_idle_tx_diag.recorded++;
}

static int u560_cp_idle_tx_append(char *buffer, size_t buffer_len, size_t *used, const char *fmt, ...)
{
    int written;
    va_list args;

    if ((*used >= buffer_len) || (buffer_len == 0U))
    {
        return -1;
    }
    va_start(args, fmt);
    written = vsnprintf(buffer + *used, buffer_len - *used, fmt, args);
    va_end(args);
    if (written < 0)
    {
        return -1;
    }
    if ((size_t)written >= buffer_len - *used)
    {
        *used = buffer_len - 1U;
        return -1;
    }
    *used += (size_t)written;
    return 0;
}

static void u560_cp_idle_tx_format_addr(const u560_cp_idle_tx_record_t *record,
                                         const uint8_t *addr,
                                         char *out,
                                         size_t out_len)
{
    if (record->ip_version == 4U)
    {
        (void)snprintf(out, out_len, "%u.%u.%u.%u", addr[12], addr[13], addr[14], addr[15]);
    }
    else if (record->ip_version == 6U)
    {
        (void)snprintf(out, out_len, "%x:%x:%x:%x:%x:%x:%x:%x",
                       u560_cp_idle_tx_load_be16(addr), u560_cp_idle_tx_load_be16(addr + 2U),
                       u560_cp_idle_tx_load_be16(addr + 4U), u560_cp_idle_tx_load_be16(addr + 6U),
                       u560_cp_idle_tx_load_be16(addr + 8U), u560_cp_idle_tx_load_be16(addr + 10U),
                       u560_cp_idle_tx_load_be16(addr + 12U), u560_cp_idle_tx_load_be16(addr + 14U));
    }
    else
    {
        (void)snprintf(out, out_len, "-");
    }
}

int u560_cp_idle_tx_diag_init(void)
{
    if (g_u560_cp_idle_tx_diag_registered == 0U)
    {
        if (virtio_netif_register_tx_hook(u560_cp_idle_tx_hook, NULL) != 0)
        {
            return -1;
        }
        g_u560_cp_idle_tx_diag_registered = 1U;
    }
    return 0;
}

int u560_cp_idle_tx_diag_format(char *buffer, size_t buffer_len, int clear)
{
    uint32_t write_index;
    uint32_t recorded;
    uint32_t count;
    uint32_t i;
    size_t used = 0U;

    if ((buffer == NULL) || (buffer_len == 0U))
    {
        return -1;
    }

    write_index = g_u560_cp_idle_tx_diag.write_index;
    recorded = g_u560_cp_idle_tx_diag.recorded;
    count = (recorded < U560_CP_IDLE_TX_SHOW_COUNT) ? recorded : U560_CP_IDLE_TX_SHOW_COUNT;
    (void)u560_cp_idle_tx_append(buffer, buffer_len, &used,
                                  "cp-idle-tx: hook=%s idle_seen=%lu recorded=%lu parse_fail=%lu\r\n",
                                  (g_u560_cp_idle_tx_diag_registered != 0U) ? "on" : "off",
                                  (unsigned long)g_u560_cp_idle_tx_diag.seen,
                                  (unsigned long)recorded,
                                  (unsigned long)g_u560_cp_idle_tx_diag.parse_fail);

    for (i = count; i > 0U; i--)
    {
        u560_cp_idle_tx_record_t record = g_u560_cp_idle_tx_diag.records[(write_index - i) % U560_CP_IDLE_TX_RECORD_COUNT];
        char src[48];
        char dst[48];

        u560_cp_idle_tx_format_addr(&record, record.src_addr, src, sizeof(src));
        u560_cp_idle_tx_format_addr(&record, record.dst_addr, dst, sizeof(dst));
        if ((record.flags & U560_CP_IDLE_TX_F_PORTS_VALID) != 0U)
        {
            (void)u560_cp_idle_tx_append(buffer, buffer_len, &used,
                                          "  t=%lu rrc=%lu len=%u eth=0x%04x ip%u proto=%u %s:%u -> %s:%u\r\n",
                                          (unsigned long)record.tick,
                                          (unsigned long)record.cp_rrc_state,
                                          record.frame_len,
                                          record.eth_type,
                                          record.ip_version,
                                          record.ip_proto,
                                          src,
                                          record.src_port,
                                          dst,
                                          record.dst_port);
        }
        else
        {
            (void)u560_cp_idle_tx_append(buffer, buffer_len, &used,
                                          "  t=%lu rrc=%lu len=%u eth=0x%04x ip%u proto=%u %s -> %s%s\r\n",
                                          (unsigned long)record.tick,
                                          (unsigned long)record.cp_rrc_state,
                                          record.frame_len,
                                          record.eth_type,
                                          record.ip_version,
                                          record.ip_proto,
                                          src,
                                          dst,
                                          ((record.flags & U560_CP_IDLE_TX_F_FRAGMENT) != 0U) ? " fragment" : "");
        }
    }

    if (clear != 0)
    {
        memset(&g_u560_cp_idle_tx_diag, 0, sizeof(g_u560_cp_idle_tx_diag));
    }
    return (int)used;
}
