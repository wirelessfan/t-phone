#include "lwip_ping.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/ip.h"
#include "lwip/netif.h"
#include "lwip/raw.h"
#include "lwip/tcpip.h"
#include "lwip/timeouts.h"

#define LWIP_PING_DEFAULT_COUNT         4U
#define LWIP_PING_DEFAULT_TIMEOUT_MS    1000U
#define LWIP_PING_DEFAULT_INTERVAL_MS   200U
#define LWIP_PING_DEFAULT_PAYLOAD_SIZE  32U

typedef struct {
    struct raw_pcb *pcb;
    ip_addr_t target;
    uint16_t id;
    uint16_t seq;
    uint32_t start_ms;
    uint32_t rtt_ms;
    volatile int received;
} lwip_ping_ctx_t;

static uint16_t g_lwip_ping_seq_by_netif[256];

static uint8_t lwip_ping_seq_bucket(const struct netif *netif)
{
    if (netif == NULL)
    {
        return 0U;
    }

    return netif_get_index(netif);
}

static void lwip_ping_append_text(char *buf, size_t len, size_t *used, const char *text)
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

static void lwip_ping_append_u32(char *buf, size_t len, size_t *used, uint32_t value)
{
    char tmp[10];
    size_t count = 0U;

    if ((buf == NULL) || (used == NULL) || (len == 0U))
    {
        return;
    }

    if (value == 0U)
    {
        lwip_ping_append_text(buf, len, used, "0");
        return;
    }

    while ((value > 0U) && (count < sizeof(tmp)))
    {
        tmp[count++] = (char)('0' + (value % 10U));
        value /= 10U;
    }

    while (count > 0U)
    {
        char ch[2];

        ch[0] = tmp[--count];
        ch[1] = '\0';
        lwip_ping_append_text(buf, len, used, ch);
    }
}

static void lwip_ping_append_s32(char *buf, size_t len, size_t *used, int value)
{
    uint32_t magnitude;

    if (value < 0)
    {
        lwip_ping_append_text(buf, len, used, "-");
        magnitude = (uint32_t)(-(value + 1)) + 1U;
    }
    else
    {
        magnitude = (uint32_t)value;
    }

    lwip_ping_append_u32(buf, len, used, magnitude);
}

static void lwip_ping_emit_text(lwip_ping_emit_fn emit, void *emit_ctx, const char *text)
{
    if ((emit == NULL) || (text == NULL))
    {
        return;
    }

    emit(emit_ctx, text);
}

void lwip_ping_options_init(lwip_ping_options_t *options)
{
    if (options == NULL)
    {
        return;
    }

    options->count = LWIP_PING_DEFAULT_COUNT;
    options->timeout_ms = LWIP_PING_DEFAULT_TIMEOUT_MS;
    options->interval_ms = LWIP_PING_DEFAULT_INTERVAL_MS;
    options->payload_size = LWIP_PING_DEFAULT_PAYLOAD_SIZE;
    options->bind_netif = NULL;
}

static void lwip_ping_prepare_echo(struct icmp_echo_hdr *iecho, uint16_t len, uint16_t id, uint16_t seq)
{
    uint8_t *payload = (uint8_t *)iecho + sizeof(struct icmp_echo_hdr);
    uint16_t i;

    ICMPH_TYPE_SET(iecho, ICMP_ECHO);
    ICMPH_CODE_SET(iecho, 0);
    iecho->chksum = 0;
    iecho->id = lwip_htons(id);
    iecho->seqno = lwip_htons(seq);

    for (i = 0U; i < (len - sizeof(struct icmp_echo_hdr)); i++)
    {
        payload[i] = (uint8_t)('A' + (i % 26U));
    }

    iecho->chksum = inet_chksum(iecho, len);
}

static u8_t lwip_ping_recv(void *arg, struct raw_pcb *pcb, struct pbuf *p, const ip_addr_t *addr)
{
    lwip_ping_ctx_t *ctx = (lwip_ping_ctx_t *)arg;
    struct icmp_echo_hdr *iecho;
    struct ip_hdr *iphdr;
    uint16_t ip_hdr_len;

    LWIP_UNUSED_ARG(pcb);
    LWIP_UNUSED_ARG(addr);

    if ((ctx == NULL) || (p == NULL))
    {
        return 0U;
    }

    if (p->tot_len >= (sizeof(struct ip_hdr) + sizeof(struct icmp_echo_hdr)))
    {
        iphdr = (struct ip_hdr *)p->payload;
        if ((IPH_V(iphdr) == 4U) && (IPH_PROTO(iphdr) == IP_PROTO_ICMP))
        {
            ip_hdr_len = (uint16_t)(IPH_HL(iphdr) * 4U);
            if (p->tot_len >= (ip_hdr_len + sizeof(struct icmp_echo_hdr)))
            {
                iecho = (struct icmp_echo_hdr *)((uint8_t *)p->payload + ip_hdr_len);
                if ((ICMPH_TYPE(iecho) == ICMP_ER) &&
                    (iecho->id == lwip_htons(ctx->id)) &&
                    (iecho->seqno == lwip_htons(ctx->seq)))
                {
                    if (ctx->received == 0)
                    {
                        ctx->received = 1;
                        ctx->rtt_ms = sys_now() - ctx->start_ms;
                    }
                    pbuf_free(p);
                    return 1U;
                }
            }
        }
    }
    else if (p->tot_len >= sizeof(struct icmp_echo_hdr))
    {
        iecho = (struct icmp_echo_hdr *)p->payload;
        if ((ICMPH_TYPE(iecho) == ICMP_ER) &&
            (iecho->id == lwip_htons(ctx->id)) &&
            (iecho->seqno == lwip_htons(ctx->seq)))
        {
            if (ctx->received == 0)
            {
                ctx->received = 1;
                ctx->rtt_ms = sys_now() - ctx->start_ms;
            }
            pbuf_free(p);
            return 1U;
        }
    }

    return 0U;
}

int lwip_ping_run(const ip_addr_t *target,
                  const lwip_ping_options_t *options,
                  lwip_ping_emit_fn emit,
                  void *emit_ctx,
                  lwip_ping_stats_t *stats)
{
    lwip_ping_ctx_t ctx;
    lwip_ping_options_t local_options;
    char target_str[IPADDR_STRLEN_MAX];
    uint16_t ping_size;
    uint32_t ok = 0U;
    uint32_t i;

    if (target == NULL)
    {
        return -1;
    }

    if (options == NULL)
    {
        lwip_ping_options_init(&local_options);
    }
    else
    {
        local_options = *options;
    }

    if ((local_options.count == 0U) ||
        (local_options.timeout_ms == 0U) ||
        (local_options.payload_size == 0U))
    {
        return -1;
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.target = *target;
    ctx.id = (uint16_t)(xTaskGetTickCount() & 0xFFFFU);
    ping_size = (uint16_t)(sizeof(struct icmp_echo_hdr) + local_options.payload_size);

    ctx.pcb = raw_new(IP_PROTO_ICMP);
    if (ctx.pcb != NULL)
    {
        raw_recv(ctx.pcb, lwip_ping_recv, &ctx);
        raw_bind(ctx.pcb, IP_ADDR_ANY);
        if (local_options.bind_netif != NULL)
        {
            raw_bind_netif(ctx.pcb, local_options.bind_netif);
        }
    }
    if (ctx.pcb == NULL)
    {
        lwip_ping_emit_text(emit, emit_ctx, "ping: raw pcb alloc failed\r\n");
        return -1;
    }

    ipaddr_ntoa_r(&ctx.target, target_str, sizeof(target_str));
    {
        char line[128];
        size_t used = 0U;

        line[0] = '\0';
        lwip_ping_append_text(line, sizeof(line), &used, "ping ");
        lwip_ping_append_text(line, sizeof(line), &used, target_str);
        lwip_ping_append_text(line, sizeof(line), &used, ": count=");
        lwip_ping_append_u32(line, sizeof(line), &used, local_options.count);
        lwip_ping_append_text(line, sizeof(line), &used, " timeout=");
        lwip_ping_append_u32(line, sizeof(line), &used, local_options.timeout_ms);
        lwip_ping_append_text(line, sizeof(line), &used, "ms\r\n");
        lwip_ping_emit_text(emit, emit_ctx, line);
    }

    for (i = 0U; i < local_options.count; i++)
    {
        struct pbuf *pb;
        uint32_t start_wait;
        err_t send_err = ERR_MEM;

        ctx.received = 0;
        ctx.seq = ++g_lwip_ping_seq_by_netif[lwip_ping_seq_bucket(local_options.bind_netif)];
        ctx.start_ms = sys_now();

        LOCK_TCPIP_CORE();
        pb = pbuf_alloc(PBUF_IP, ping_size, PBUF_RAM);
        if (pb != NULL)
        {
            lwip_ping_prepare_echo((struct icmp_echo_hdr *)pb->payload, ping_size, ctx.id, ctx.seq);
            send_err = raw_sendto(ctx.pcb, pb, &ctx.target);
            pbuf_free(pb);
        }
        UNLOCK_TCPIP_CORE();

        if (send_err != ERR_OK)
        {
            char line[64];
            size_t used = 0U;

            line[0] = '\0';
            lwip_ping_append_text(line, sizeof(line), &used, "seq=");
            lwip_ping_append_u32(line, sizeof(line), &used, ctx.seq);
            lwip_ping_append_text(line, sizeof(line), &used, " send failed (");
            lwip_ping_append_s32(line, sizeof(line), &used, (int)send_err);
            lwip_ping_append_text(line, sizeof(line), &used, ")\r\n");
            lwip_ping_emit_text(emit, emit_ctx, line);
            if (local_options.interval_ms > 0U)
            {
                vTaskDelay(pdMS_TO_TICKS(local_options.interval_ms));
            }
            continue;
        }

        start_wait = sys_now();
        while ((ctx.received == 0) && ((sys_now() - start_wait) < local_options.timeout_ms))
        {
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        if (ctx.received != 0)
        {
            ok++;
            char line[64];
            size_t used = 0U;

            line[0] = '\0';
            lwip_ping_append_text(line, sizeof(line), &used, "reply seq=");
            lwip_ping_append_u32(line, sizeof(line), &used, ctx.seq);
            lwip_ping_append_text(line, sizeof(line), &used, " time=");
            lwip_ping_append_u32(line, sizeof(line), &used, ctx.rtt_ms);
            lwip_ping_append_text(line, sizeof(line), &used, "ms\r\n");
            lwip_ping_emit_text(emit, emit_ctx, line);
        }
        else
        {
            char line[48];
            size_t used = 0U;

            line[0] = '\0';
            lwip_ping_append_text(line, sizeof(line), &used, "timeout seq=");
            lwip_ping_append_u32(line, sizeof(line), &used, ctx.seq);
            lwip_ping_append_text(line, sizeof(line), &used, "\r\n");
            lwip_ping_emit_text(emit, emit_ctx, line);
        }

        if ((i + 1U) < local_options.count && (local_options.interval_ms > 0U))
        {
            vTaskDelay(pdMS_TO_TICKS(local_options.interval_ms));
        }
    }

    LOCK_TCPIP_CORE();
    raw_remove(ctx.pcb);
    UNLOCK_TCPIP_CORE();

    {
        char line[64];
        size_t used = 0U;

        line[0] = '\0';
        lwip_ping_append_text(line, sizeof(line), &used, "done: tx=");
        lwip_ping_append_u32(line, sizeof(line), &used, local_options.count);
        lwip_ping_append_text(line, sizeof(line), &used, " rx=");
        lwip_ping_append_u32(line, sizeof(line), &used, ok);
        lwip_ping_append_text(line, sizeof(line), &used, " loss=");
        lwip_ping_append_u32(line, sizeof(line), &used, local_options.count - ok);
        lwip_ping_append_text(line, sizeof(line), &used, "\r\n");
        lwip_ping_emit_text(emit, emit_ctx, line);
    }

    if (stats != NULL)
    {
        stats->transmitted = local_options.count;
        stats->received = ok;
    }

    return 0;
}

int lwip_ping_run_ipv4_string(const char *target,
                              const lwip_ping_options_t *options,
                              lwip_ping_emit_fn emit,
                              void *emit_ctx,
                              lwip_ping_stats_t *stats)
{
    ip_addr_t addr;

    if ((target == NULL) || !ipaddr_aton(target, &addr))
    {
        lwip_ping_emit_text(emit, emit_ctx, "ping: invalid ip\r\n");
        return -1;
    }

    return lwip_ping_run(&addr, options, emit, emit_ctx, stats);
}
