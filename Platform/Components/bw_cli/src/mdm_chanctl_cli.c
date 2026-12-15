/***************************************************************************
File name   : mdm_chanctl_cli.c
Description : AP modem channel status, test TX and explicit test RX capture.
***************************************************************************/
#include "cli_app.h"
#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"
#include "task.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(ENABLE_U560_CONTROL_PLANE) && ENABLE_U560_CONTROL_PLANE == 1
#include "bw_mdm_chan_internal.h"

#define MDM_CLI_PREVIEW 32u

typedef struct
{
    uint32_t tx_ok;
    uint32_t tx_err;
    uint32_t tx_bytes;
    uint32_t rx_count;
    uint32_t rx_bytes;
    uint32_t last_flags;
    uint16_t last_len;
    uint8_t preview[MDM_CLI_PREVIEW];
} mdm_cli_stats_t;

static mdm_cli_stats_t s_stats[MDM_CHAN_ID_MAX];

static int prvEquals(const char *p, BaseType_t len, const char *word)
{
    return p != NULL && len >= 0 && (size_t)len == strlen(word) &&
           memcmp(p, word, (size_t)len) == 0;
}

static int prvChannel(const char *p, BaseType_t len, uint8_t *channel)
{
    if (p == NULL || len != 1 || p[0] < '0' || (unsigned)(p[0] - '0') >= MDM_CHAN_ID_MAX) return 0;
    *channel = (uint8_t)(p[0] - '0');
    return 1;
}

static const char *prvRc(int rc)
{
    switch (rc)
    {
        case MODEM_CTL_CHAN_OK: return "submitted";
        case MODEM_CTL_CHAN_ERR_BUSY: return "busy";
        case MODEM_CTL_CHAN_ERR_STATE: return "not-ready";
        case MODEM_CTL_CHAN_ERR_TOO_LARGE: return "too-large";
        case MODEM_CTL_CHAN_ERR_BAD_DESC: return "bad-desc";
        default: return "invalid";
    }
}

/* Called by cp_rx: bounded capture only, no UART/CLI output or business work. */
static void prvCapture(const void *data, uint16_t len, uint32_t flags, void *user)
{
    mdm_cli_stats_t *stats = user;
    size_t take = len < MDM_CLI_PREVIEW ? len : MDM_CLI_PREVIEW;
    taskENTER_CRITICAL();
    stats->rx_count++;
    stats->rx_bytes += len;
    stats->last_len = len;
    stats->last_flags = flags;
    memset(stats->preview, 0, sizeof(stats->preview));
    if (take != 0u) memcpy(stats->preview, data, take);
    taskEXIT_CRITICAL();
}

static void prvShowRx(const bw_mdm_chan_status_t *status)
{
    for (uint8_t channel = 0u; channel < MDM_CHAN_ID_MAX; channel++)
    {
        mdm_cli_stats_t stats;
        char hex[MDM_CLI_PREVIEW * 2u + 1u];
        static const char digits[] = "0123456789ABCDEF";
        size_t take;
        const char *owner = "free";
        taskENTER_CRITICAL();
        stats = s_stats[channel];
        taskEXIT_CRITICAL();
        if ((status->rx_used_mask & (1u << channel)) != 0u)
            owner = (status->cli_rx_mask & (1u << channel)) != 0u ? "cli" : "app";
        take = stats.last_len < MDM_CLI_PREVIEW ? stats.last_len : MDM_CLI_PREVIEW;
        for (size_t i = 0u; i < take; i++)
        {
            hex[2u * i] = digits[stats.preview[i] >> 4];
            hex[2u * i + 1u] = digits[stats.preview[i] & 15u];
        }
        hex[2u * take] = '\0';
        cli_app_printf("ch=%u owner=%s cli_tx=%lu err=%lu bytes=%lu cli_rx=%lu bytes=%lu last=%u flags=%lu\r\n",
            (unsigned)channel, owner, (unsigned long)stats.tx_ok, (unsigned long)stats.tx_err,
            (unsigned long)stats.tx_bytes, (unsigned long)stats.rx_count,
            (unsigned long)stats.rx_bytes, (unsigned)stats.last_len, (unsigned long)stats.last_flags);
        if (stats.rx_count != 0u)
            cli_app_printf("  last_hex=%s%s\r\n", hex, stats.last_len > MDM_CLI_PREVIEW ? "..." : "");
    }
}

static unsigned prvBitCount(uint16_t bits)
{
    unsigned count = 0u;
    for (; bits != 0u; bits &= (uint16_t)(bits - 1u)) count++;
    return count;
}

/* Toggle 位图不能直接当占用图；已释放的槽位允许 prod/free 同时为 1。 */
static void prvShowPool(const bw_mdm_chan_status_t *status)
{
    if (status->initialized == 0u) { cli_app_printf("pool not initialized\r\n"); return; }
    for (unsigned dir = 0u; dir < 2u; dir++)
    {
        const bw_mdm_chan_pool_status_t *p = &status->pool[dir];
        uint16_t small = (uint16_t)((p->small_prod ^ p->small_free) & ((1u << MODEM_CTL_POOL_SMALL_CNT) - 1u));
        uint16_t k1 = (uint16_t)((p->k1_prod ^ p->k1_free) & ((1u << MODEM_CTL_POOL_K1_CNT) - 1u));
        cli_app_printf("pool %s alloc=%lu free=%lu busy=%lu\r\n", dir == 0u ? "AP->CP" : "CP->AP",
            (unsigned long)p->alloc_cnt, (unsigned long)p->free_cnt, (unsigned long)p->busy_cnt);
        cli_app_printf("  small 192B prod=0x%04X free=0x%04X used=0x%04X slots=%u/%u\r\n",
            (unsigned)p->small_prod, (unsigned)p->small_free, (unsigned)small,
            prvBitCount(small), (unsigned)MODEM_CTL_POOL_SMALL_CNT);
        cli_app_printf("  k1   1024B prod=0x%04X free=0x%04X used=0x%04X slots=%u/%u\r\n",
            (unsigned)p->k1_prod, (unsigned)p->k1_free, (unsigned)k1,
            prvBitCount(k1), (unsigned)MODEM_CTL_POOL_K1_CNT);
    }
}

static void prvStatus(int rx_only)
{
    bw_mdm_chan_status_t status;
    bw_mdm_chan_get_status(&status);
    if (!rx_only)
    {
        const mdm_chan_shm_desc_t *d = &status.shm;
        const mdm_chan_diag_t *s = &status.diag;
        cli_app_printf("mdm_chanctl: init=%u ready=%u voice=%u worker=cp_rx\r\n",
            (unsigned)status.initialized, (unsigned)status.ready, (unsigned)status.voice_ready);
        cli_app_printf("shm=0x%08lX ap_magic=0x%08lX cp_magic=0x%08lX ver=%lu/%lu flags=0x%lX/0x%lX cp_ready=%lu\r\n",
            (unsigned long)MDM_CHAN_SHM_DESC_BASE, (unsigned long)d->magic, (unsigned long)d->cp_magic,
            (unsigned long)d->version, (unsigned long)d->cp_version,
            (unsigned long)d->flags, (unsigned long)d->cp_flags, (unsigned long)d->cp_ready);
        cli_app_printf("pool=0x%08lX/%lu voice=0x%08lX/%lu\r\n",
            (unsigned long)d->pool_addr, (unsigned long)d->pool_size,
            (unsigned long)d->voice_addr, (unsigned long)d->voice_size);
        cli_app_printf("total: tx=%lu tx_err=%lu rx=%lu rx_err=%lu handshake=%lu resync=%lu legacy=%lu bell_err=%lu fast=%lu fallback=%lu\r\n",
            (unsigned long)s->tx_ok, (unsigned long)s->tx_err,
            (unsigned long)s->rx_ok, (unsigned long)s->rx_err,
            (unsigned long)s->handshake_ok, (unsigned long)s->aux_resync,
            (unsigned long)s->legacy_rx_ok, (unsigned long)s->voice_bell_err,
            (unsigned long)s->fast_tx_ok, (unsigned long)s->fast_fallback);
        prvShowPool(&status);
    }
    prvShowRx(&status);
}

static int prvHex(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Validate the complete hex input before sending; odd/invalid bytes send nothing. */
static void prvSend(uint8_t channel, const char *payload, int hex_mode)
{
    size_t len = strlen(payload);
    uint8_t *bytes = NULL;
    int rc;
    if (hex_mode)
    {
        size_t digits = 0u;
        for (const char *p = payload; *p != '\0'; p++)
        {
            if (isspace((unsigned char)*p)) continue;
            if (prvHex((unsigned char)*p) < 0) { cli_app_printf("invalid hex; nothing sent\r\n"); return; }
            digits++;
        }
        if ((digits & 1u) != 0u) { cli_app_printf("odd hex digit count; nothing sent\r\n"); return; }
        len = digits / 2u;
    }
    if (len > MODEM_CTL_POOL_MAX_LEN) { cli_app_printf("payload exceeds 2048 bytes\r\n"); return; }
    if (hex_mode && len != 0u)
    {
        size_t index = 0u;
        int high = -1;
        bytes = pvPortMalloc(len);
        if (bytes == NULL) { cli_app_printf("no memory; nothing sent\r\n"); return; }
        for (const char *p = payload; *p != '\0'; p++)
        {
            int value;
            if (isspace((unsigned char)*p)) continue;
            value = prvHex((unsigned char)*p);
            if (high < 0) high = value;
            else { bytes[index++] = (uint8_t)((high << 4) | value); high = -1; }
        }
    }
    if (channel == MDM_CHAN_ID_DIAG)
    {
        /* Idle ch3 auto-binds CLI capture before TX; busy app binding is untouched. */
        (void)bw_mdm_chan_cli_bind(channel, prvCapture, &s_stats[channel], 1);
    }
    rc = bw_mdm_chan_send_ch(channel, bytes != NULL ? (const void *)bytes : (const void *)payload,
                             (uint16_t)len, MDM_CHAN_FLAG_NORMAL);
    if (bytes != NULL) vPortFree(bytes);
    taskENTER_CRITICAL();
    if (rc == MODEM_CTL_CHAN_OK) { s_stats[channel].tx_ok++; s_stats[channel].tx_bytes += (uint32_t)len; }
    else s_stats[channel].tx_err++;
    taskEXIT_CRITICAL();
    cli_app_printf("send ch=%u len=%u rc=%d (%s); submission is not peer acknowledgement\r\n",
                   (unsigned)channel, (unsigned)len, rc, prvRc(rc));
}

static BaseType_t prvCommand(char *out, size_t cap, const char *line)
{
    BaseType_t len = 0, channel_len = 0, mode_len = 0;
    const char *op = FreeRTOS_CLIGetParameter(line, 1u, &len);
    const char *channel_text;
    const char *mode;
    uint8_t channel;
    if (cap != 0u) out[0] = '\0';
    if (op == NULL || prvEquals(op, len, "status")) { prvStatus(0); return pdFALSE; }
    if (prvEquals(op, len, "rx")) { prvStatus(1); return pdFALSE; }
    if (prvEquals(op, len, "pool"))
    {
        bw_mdm_chan_status_t status;
        bw_mdm_chan_get_status(&status);
        prvShowPool(&status);
        return pdFALSE;
    }
    if (prvEquals(op, len, "clear"))
    {
        taskENTER_CRITICAL();
        memset(s_stats, 0, sizeof(s_stats));
        taskEXIT_CRITICAL();
        cli_app_printf("CLI test counters cleared; transport counters and bindings retained\r\n");
        return pdFALSE;
    }
    channel_text = FreeRTOS_CLIGetParameter(line, 2u, &channel_len);
    mode = FreeRTOS_CLIGetParameter(line, 3u, &mode_len);
    if (prvChannel(channel_text, channel_len, &channel))
    {
        if (prvEquals(op, len, "send") || prvEquals(op, len, "sendhex"))
        {
            prvSend(channel, mode != NULL ? mode : "", prvEquals(op, len, "sendhex"));
            return pdFALSE;
        }
        if (prvEquals(op, len, "listen") &&
            (prvEquals(mode, mode_len, "on") || prvEquals(mode, mode_len, "off")))
        {
            BaseType_t extra_len;
            if (FreeRTOS_CLIGetParameter(line, 4u, &extra_len) == NULL)
            {
                int enable = prvEquals(mode, mode_len, "on");
                int rc = bw_mdm_chan_cli_bind(channel, prvCapture, &s_stats[channel], enable);
                cli_app_printf("listen ch=%u %s rc=%d%s\r\n", (unsigned)channel,
                    enable ? "on" : "off", rc,
                    rc == MODEM_CTL_CHAN_ERR_BUSY ? " (owned by application; unchanged)" : "");
                return pdFALSE;
            }
        }
    }
    cli_app_printf("mdm_chanctl [status|pool|rx|clear]\r\n"
                   "mdm_chanctl send <0..3> [text including spaces]\r\n"
                   "mdm_chanctl sendhex <0..3> [hex bytes, spaces allowed]\r\n"
                   "mdm_chanctl listen <0..3> on|off\r\n"
                   "ch3 auto-captures on send when free; other free channels use listen; no automatic echo.\r\n");
    return pdFALSE;
}

void mdm_chanctl_cli_register(void)
{
    static const CLI_Command_Definition_t command =
    {
        "mdm_chanctl",
        "mdm_chanctl [status|pool|rx|send|sendhex|listen|clear]:\r\n Modem channel diagnostics and explicit test traffic\r\n",
        prvCommand, -1
    };
    (void)FreeRTOS_CLIRegisterCommand(&command);
}
#else
void mdm_chanctl_cli_register(void) {}
#endif
