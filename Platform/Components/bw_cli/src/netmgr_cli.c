/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : netmgr_cli.c
Description : Network interface and ping commands.
History:
***************************************************************************/

#include "u560_netmgr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"

#include "bsp_uart.h"
#include "lwip/api.h"
#include "lwip/dhcp.h"
#include "lwip/ip4_addr.h"
#include "lwip/ip4.h"
#include "lwip/ip6_addr.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"

#include "lwip_ping.h"

#define U560_NETMGR_CLI_MAX_LEN         128U
#define U560_NETMGR_IFCONFIG_ARGC_MAX   2U
#define U560_NETMGR_PING_ARGC_MAX       8U

typedef struct
{
    char *buf;
    size_t len;
    size_t used;
    int stream_uart;
} u560_text_sink_t;

static BaseType_t u560_ifconfig_command(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t u560_ping_command(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static void u560_netmgr_format_ifname(const struct netif *netif, char *buf, size_t len);

static const CLI_Command_Definition_t xIfconfigCommand =
{
    "ifconfig",
    "\r\nifconfig [<ifname>|-a]:\r\n Show one interface or all registered interfaces\r\n\r\n",
    u560_ifconfig_command,
    -1
};

static const CLI_Command_Definition_t xPingCommand =
{
    "ping",
    "\r\nping [-I <ifname>] <host|ip> [count] [timeout_ms] [interval_ms] [payload_size]:\r\n Send ICMP echo requests through the selected netif\r\n\r\n",
    u560_ping_command,
    -1
};

static void u560_append_text(char *buf, size_t len, size_t *used, const char *text)
{
    if ((buf == NULL) || (used == NULL) || (text == NULL) || (len == 0U))
    {
        return;
    }

    while ((*text != '\0') && ((*used + 1U) < len))
    {
        buf[*used] = *text;
        (*used)++;
        text++;
    }
    buf[*used] = '\0';
}

static void u560_set_text(char *buf, size_t len, const char *text)
{
    size_t used = 0U;

    if ((buf == NULL) || (len == 0U))
    {
        return;
    }

    buf[0] = '\0';
    u560_append_text(buf, len, &used, text);
}

static void u560_append_char(char *buf, size_t len, size_t *used, char ch)
{
    char text[2];

    text[0] = ch;
    text[1] = '\0';
    u560_append_text(buf, len, used, text);
}

static void u560_append_u32(char *buf, size_t len, size_t *used, uint32_t value)
{
    char tmp[10];
    size_t count = 0U;

    if ((buf == NULL) || (used == NULL) || (len == 0U))
    {
        return;
    }

    if (value == 0U)
    {
        u560_append_text(buf, len, used, "0");
        return;
    }

    while ((value > 0U) && (count < sizeof(tmp)))
    {
        tmp[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    }

    while (count > 0U)
    {
        u560_append_char(buf, len, used, tmp[--count]);
    }
}

static void u560_ping_emit(void *ctx, const char *text)
{
    u560_text_sink_t *sink = (u560_text_sink_t *)ctx;

    if ((sink == NULL) || (text == NULL))
    {
        return;
    }

    if (sink->stream_uart != 0)
    {
        bsp_uart_write(text, (int)strlen(text));
        return;
    }

    u560_append_text(sink->buf, sink->len, &sink->used, text);
}

static int u560_parse_command(const char *command, char *buf, size_t buf_len, char *argv[], size_t max_args)
{
    char *cursor;
    size_t argc = 0U;

    if ((command == NULL) || (buf == NULL) || (argv == NULL) || (buf_len == 0U) || (max_args == 0U))
    {
        return -1;
    }

    strncpy(buf, command, buf_len - 1U);
    buf[buf_len - 1U] = '\0';

    cursor = buf;
    while (*cursor != '\0')
    {
        while ((*cursor == ' ') || (*cursor == '\t'))
        {
            cursor++;
        }

        if (*cursor == '\0')
        {
            break;
        }

        if (argc >= max_args)
        {
            return -1;
        }

        argv[argc++] = cursor;
        while ((*cursor != '\0') && (*cursor != ' ') && (*cursor != '\t'))
        {
            cursor++;
        }

        if (*cursor == '\0')
        {
            break;
        }

        *cursor = '\0';
        cursor++;
    }

    return (int)argc;
}

static int u560_parse_u32(const char *param, uint32_t *value_out)
{
    char *end = NULL;
    unsigned long value;

    if ((param == NULL) || (value_out == NULL) || (param[0] == '\0'))
    {
        return -1;
    }

    value = strtoul(param, &end, 10);
    if ((end == NULL) || (*end != '\0'))
    {
        return -1;
    }

    *value_out = (uint32_t)value;
    return 0;
}

static int u560_ping_resolve_target(const char *target,
                                    ip_addr_t *addr_out,
                                    u560_text_sink_t *sink,
                                    const struct netif *netif)
{
    err_t err;
    char line[160];
    char addr_text[IPADDR_STRLEN_MAX];
    char ifname[16];
    size_t used = 0U;

    if ((target == NULL) || (addr_out == NULL))
    {
        return -1;
    }

    if (ipaddr_aton(target, addr_out) != 0)
    {
        return 0;
    }

    err = netconn_gethostbyname(target, addr_out);
    if (err != ERR_OK)
    {
        if (sink != NULL)
        {
            line[0] = '\0';
            u560_append_text(line, sizeof(line), &used, "ping: resolve failed for ");
            u560_append_text(line, sizeof(line), &used, target);
            u560_append_text(line, sizeof(line), &used, "\r\n");
            u560_ping_emit(sink, line);
        }
        return -1;
    }

    if (IP_IS_V4(addr_out) == 0)
    {
        if (sink != NULL)
        {
            u560_ping_emit(sink, "ping: resolved address is not IPv4\r\n");
        }
        return -1;
    }

    if (sink != NULL)
    {
        line[0] = '\0';
        addr_text[0] = '\0';
        u560_netmgr_format_ifname(netif, ifname, sizeof(ifname));
        (void)ipaddr_ntoa_r(addr_out, addr_text, sizeof(addr_text));
        u560_append_text(line, sizeof(line), &used, "ping: resolved ");
        u560_append_text(line, sizeof(line), &used, target);
        u560_append_text(line, sizeof(line), &used, " -> ");
        u560_append_text(line, sizeof(line), &used, addr_text);
        if (ifname[0] != '\0')
        {
            u560_append_text(line, sizeof(line), &used, " via ");
            u560_append_text(line, sizeof(line), &used, ifname);
        }
        u560_append_text(line, sizeof(line), &used, "\r\n");
        u560_ping_emit(sink, line);
    }

    return 0;
}

static const char *u560_netmgr_kind_name(u560_netif_kind_t kind)
{
    switch (kind)
    {
        case U560_NETIF_KIND_5GNET:
            return "5gnet";
        case U560_NETIF_KIND_BR_LAN:
            return "br_lan";
        case U560_NETIF_KIND_ETHERNET:
            return "ethernet";
        case U560_NETIF_KIND_WIFI:
            return "wifi";
        case U560_NETIF_KIND_USB_RNDIS:
            return "usb_rndis";
        default:
            return "unknown";
    }
}

static const char *u560_netmgr_role_name(u560_netif_role_t role)
{
    switch (role)
    {
        case U560_NETIF_ROLE_WAN:
            return "wan";
        case U560_NETIF_ROLE_LAN:
            return "lan";
        default:
            return "unknown";
    }
}

static int u560_netmgr_has_ipv4(struct netif *netif)
{
    int has_ipv4 = 0;

    if (netif == NULL)
    {
        return 0;
    }

    LOCK_TCPIP_CORE();
    has_ipv4 = ip4_addr_isany_val(*netif_ip4_addr(netif)) ? 0 : 1;
    UNLOCK_TCPIP_CORE();

    return has_ipv4;
}

static void u560_netmgr_format_ifname(const struct netif *netif, char *buf, size_t len)
{
    if ((buf == NULL) || (len == 0U))
    {
        return;
    }

    if (netif == NULL)
    {
        buf[0] = '\0';
        return;
    }

    (void)snprintf(buf, len, "%c%c%u", netif->name[0], netif->name[1], (unsigned int)netif->num);
}

static void u560_netmgr_append_status(char *buf, size_t len, size_t *used, struct netif *netif)
{
    char ifname[8];
    char ip[20];
    char mask[20];
    char gw[20];
    const char *alias;
    const char *role;
    uint32_t is_default;
    uint32_t link_up;
    uint32_t admin_up;
    uint32_t dhcp_ok;

    if ((buf == NULL) || (used == NULL) || (netif == NULL))
    {
        return;
    }

    alias = u560_netmgr_get_netif_alias(netif);
    role = u560_netmgr_role_name(u560_netmgr_get_netif_role(netif));
    u560_netmgr_format_ifname(netif, ifname, sizeof(ifname));

    LOCK_TCPIP_CORE();
    ip4addr_ntoa_r(netif_ip4_addr(netif), ip, sizeof(ip));
    ip4addr_ntoa_r(netif_ip4_netmask(netif), mask, sizeof(mask));
    ip4addr_ntoa_r(netif_ip4_gw(netif), gw, sizeof(gw));
    is_default = (netif_default == netif) ? 1U : 0U;
    link_up = netif_is_link_up(netif) ? 1U : 0U;
    admin_up = netif_is_up(netif) ? 1U : 0U;
    dhcp_ok = dhcp_supplied_address(netif) ? 1U : 0U;
    UNLOCK_TCPIP_CORE();

    u560_append_text(buf, len, used, "if=");
    u560_append_text(buf, len, used, ifname);
    if ((alias != NULL) && (alias[0] != '\0'))
    {
        u560_append_text(buf, len, used, " alias=");
        u560_append_text(buf, len, used, alias);
    }
    u560_append_text(buf, len, used, " kind=");
    u560_append_text(buf, len, used,
                     u560_netmgr_kind_name(u560_netmgr_get_netif_kind(netif)));
    u560_append_text(buf, len, used, " role=");
    u560_append_text(buf, len, used, role);
    u560_append_text(buf, len, used, " default=");
    u560_append_u32(buf, len, used, is_default);
    u560_append_text(buf, len, used, " link=");
    u560_append_u32(buf, len, used, link_up);
    u560_append_text(buf, len, used, " up=");
    u560_append_u32(buf, len, used, admin_up);
    u560_append_text(buf, len, used, " dhcp=");
    u560_append_u32(buf, len, used, dhcp_ok);
    u560_append_text(buf, len, used, " mtu=");
    u560_append_u32(buf, len, used, (u32_t)netif->mtu);
    u560_append_text(buf, len, used, "\r\nip=");
    u560_append_text(buf, len, used, ip);
    u560_append_text(buf, len, used, " mask=");
    u560_append_text(buf, len, used, mask);
    u560_append_text(buf, len, used, " gw=");
    u560_append_text(buf, len, used, gw);
    u560_append_text(buf, len, used, "\r\n");

#if LWIP_IPV6
    {
        int i;
        char ip6str[IP6ADDR_STRLEN_MAX];
        for (i = 0; i < LWIP_IPV6_NUM_ADDRESSES; i++)
        {
            LOCK_TCPIP_CORE();
            if (ip6_addr_isvalid(netif_ip6_addr_state(netif, i)))
            {
                ip6addr_ntoa_r(netif_ip6_addr(netif, i), ip6str, sizeof(ip6str));
                UNLOCK_TCPIP_CORE();
                u560_append_text(buf, len, used, "ip6=");
                u560_append_text(buf, len, used, ip6str);
                u560_append_text(buf, len, used, "\r\n");
            }
            else
            {
                UNLOCK_TCPIP_CORE();
            }
        }
    }
#endif /* LWIP_IPV6 */
}

static BaseType_t u560_netmgr_write_default_status(char *pcWriteBuffer, size_t xWriteBufferLen)
{
    struct netif *netif;
    size_t used = 0U;

    netif = u560_netmgr_get_default_netif();
    if (netif == NULL)
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "network not ready\r\n");
        return pdFALSE;
    }

    if ((pcWriteBuffer == NULL) || (xWriteBufferLen == 0U))
    {
        return pdFALSE;
    }

    pcWriteBuffer[0] = '\0';
    u560_netmgr_append_status(pcWriteBuffer, xWriteBufferLen, &used, netif);
    return pdFALSE;
}

static BaseType_t u560_netmgr_write_all_status(char *pcWriteBuffer, size_t xWriteBufferLen)
{
    size_t used = 0U;
    struct netif *netif;
    unsigned int cursor = 0U;
    uint32_t seen = 0U;

    if ((pcWriteBuffer == NULL) || (xWriteBufferLen == 0U))
    {
        return pdFALSE;
    }

    pcWriteBuffer[0] = '\0';
    while ((netif = u560_netmgr_next_netif(&cursor)) != NULL)
    {
        if (seen != 0U)
        {
            u560_append_text(pcWriteBuffer, xWriteBufferLen, &used, "\r\n");
        }

        u560_netmgr_append_status(pcWriteBuffer, xWriteBufferLen, &used, netif);
        seen++;
    }

    if (seen == 0U)
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "network not ready\r\n");
    }

    return pdFALSE;
}

static BaseType_t u560_ifconfig_command(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    char command_buf[U560_NETMGR_CLI_MAX_LEN];
    char *argv[U560_NETMGR_IFCONFIG_ARGC_MAX];
    struct netif *netif;
    size_t used = 0U;
    int argc;

    argc = u560_parse_command(pcCommandString,
                              command_buf,
                              sizeof(command_buf),
                              argv,
                              U560_NETMGR_IFCONFIG_ARGC_MAX);

    if ((argc < 1) || (argc > 2))
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "usage: ifconfig [<ifname>|-a]\r\n");
        return pdFALSE;
    }

    if (argc == 1)
    {
        return u560_netmgr_write_default_status(pcWriteBuffer, xWriteBufferLen);
    }

    if (strcmp(argv[1], "-a") == 0)
    {
        return u560_netmgr_write_all_status(pcWriteBuffer, xWriteBufferLen);
    }

    netif = u560_netmgr_find_netif(argv[1]);
    if (netif == NULL)
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "ifconfig: unknown interface\r\n");
        return pdFALSE;
    }

    if ((pcWriteBuffer == NULL) || (xWriteBufferLen == 0U))
    {
        return pdFALSE;
    }

    pcWriteBuffer[0] = '\0';
    u560_netmgr_append_status(pcWriteBuffer, xWriteBufferLen, &used, netif);
    return pdFALSE;
}

static BaseType_t u560_ping_command(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    char command_buf[U560_NETMGR_CLI_MAX_LEN];
    char *argv[U560_NETMGR_PING_ARGC_MAX];
    lwip_ping_options_t options;
    u560_text_sink_t sink;
    ip_addr_t target_addr;
    struct netif *netif;
    const char *target;
    uint32_t count = 0U;
    uint32_t timeout_ms = 0U;
    uint32_t interval_ms = 0U;
    uint32_t payload_size = 0U;
    int argc;
    int argi = 1;

    argc = u560_parse_command(pcCommandString,
                              command_buf,
                              sizeof(command_buf),
                              argv,
                              U560_NETMGR_PING_ARGC_MAX);

    if (argc < 2)
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "usage: ping [-I <ifname>] <host|ip> [count] [timeout_ms] [interval_ms] [payload_size]\r\n");
        return pdFALSE;
    }

    netif = NULL;
    if ((argc >= 4) && (strcmp(argv[argi], "-I") == 0))
    {
        netif = u560_netmgr_find_netif(argv[argi + 1]);
        if (netif == NULL)
        {
            u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: unknown interface\r\n");
            return pdFALSE;
        }
        argi += 2;
    }

    if (((argc - argi) < 1) || ((argc - argi) > 5))
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "usage: ping [-I <ifname>] <host|ip> [count] [timeout_ms] [interval_ms] [payload_size]\r\n");
        return pdFALSE;
    }

    target = argv[argi++];

    /* If no -I flag, use ip4_route() to select the outgoing interface based on
     * the destination address. Fall back to default then WAN netif for
     * hostnames or unresolvable destinations. */
    if (netif == NULL)
    {
        ip4_addr_t dest4;
        if (ip4addr_aton(target, &dest4))
        {
            LOCK_TCPIP_CORE();
            netif = ip4_route(&dest4);
            UNLOCK_TCPIP_CORE();
        }
        if (netif == NULL)
        {
            netif = u560_netmgr_get_default_netif();
        }
        if (netif == NULL)
        {
            netif = u560_netmgr_get_wan_netif();
        }
    }

    if (netif == NULL)
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: network not ready\r\n");
        return pdFALSE;
    }

    if (u560_netmgr_has_ipv4(netif) == 0)
    {
        u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: selected netif has no IPv4 address\r\n");
        return pdFALSE;
    }

    lwip_ping_options_init(&options);
    options.bind_netif = netif;

    if (argi < argc)
    {
        if ((u560_parse_u32(argv[argi], &count) != 0) || (count == 0U))
        {
            u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: invalid count\r\n");
            return pdFALSE;
        }
        options.count = count;
        argi++;
    }

    if (argi < argc)
    {
        if ((u560_parse_u32(argv[argi], &timeout_ms) != 0) || (timeout_ms == 0U))
        {
            u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: invalid timeout\r\n");
            return pdFALSE;
        }
        options.timeout_ms = timeout_ms;
        argi++;
    }

    if (argi < argc)
    {
        if (u560_parse_u32(argv[argi], &interval_ms) != 0)
        {
            u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: invalid interval\r\n");
            return pdFALSE;
        }
        options.interval_ms = interval_ms;
        argi++;
    }

    if (argi < argc)
    {
        if ((u560_parse_u32(argv[argi], &payload_size) != 0) || (payload_size == 0U) || (payload_size > 1500U))
        {
            u560_set_text(pcWriteBuffer, xWriteBufferLen, "ping: invalid payload_size\r\n");
            return pdFALSE;
        }
        options.payload_size = (uint16_t)payload_size;
    }

    sink.buf = pcWriteBuffer;
    sink.len = xWriteBufferLen;
    sink.used = 0U;
    sink.stream_uart = 1;
    if (sink.len > 0U)
    {
        sink.buf[0] = '\0';
    }

    if (u560_ping_resolve_target(target, &target_addr, &sink, netif) != 0)
    {
        return pdFALSE;
    }

    (void)lwip_ping_run(&target_addr, &options, u560_ping_emit, &sink, NULL);
    return pdFALSE;
}

void u560_netmgr_register_cli(void)
{
    static BaseType_t xRegistered = pdFALSE;

    if (!ENABLE_U560_CLI || (xRegistered != pdFALSE))
    {
        return;
    }

    (void)FreeRTOS_CLIRegisterCommand(&xIfconfigCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xPingCommand);
    xRegistered = pdTRUE;
}
