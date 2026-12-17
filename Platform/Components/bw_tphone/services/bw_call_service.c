/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_call_service.c
Description : Call state machine and audio/radio state for U560 T-Phone.
***************************************************************************/

#include "bw_call_service.h"
#include "bw_pb_service.h"
#include "bw_cl_service.h"
#include "bw_modem_if.h"
#include "tphone_eventbus.h"
#include <stdio.h>
#include <string.h>

static bw_call_ctx_t s_ctx;

static void prvResolvePeerName(const char *number)
{
    bw_pb_entry_t pb;
    s_ctx.peer_name[0] = '\0';
    if (bw_pb_find_by_number(number, &pb) == 0) {
        strncpy(s_ctx.peer_name, pb.name, sizeof(s_ctx.peer_name) - 1u);
        s_ctx.peer_name[sizeof(s_ctx.peer_name) - 1u] = '\0';
    }
}

void bw_call_init(void)
{
    memset(&s_ctx, 0, sizeof(s_ctx));
    s_ctx.state   = TPHONE_STATE_IDLE;
    s_ctx.vol     = 5u;
    s_ctx.wifi_on = 1u;
}

void bw_call_tick_1s(uint32_t uptime_secs)
{
    s_ctx.uptime_secs = uptime_secs;
    if (s_ctx.state == TPHONE_STATE_CALLING) {
        s_ctx.ring_secs++;
        /* Offline fallback if QEMU cp-present=off or mdm_chan not attached yet */
        if (s_ctx.ims_managed == 0u && s_ctx.ring_secs >= 2u) {
            s_ctx.state     = TPHONE_STATE_IN_CALL;
            s_ctx.call_secs = 0u;
            tphone_eventbus_post(TPHONE_EVT_CALL_STATE, (uint32_t)s_ctx.state, s_ctx.peer_number);
        }
    } else if (s_ctx.state == TPHONE_STATE_IN_CALL || s_ctx.state == TPHONE_STATE_SOS) {
        s_ctx.call_secs++;
    }
}

void bw_call_dial(const char *number, uint8_t is_sos)
{
    if (number == NULL || number[0] == '\0') {
        return;
    }
    memset(s_ctx.peer_number, 0, sizeof(s_ctx.peer_number));
    strncpy(s_ctx.peer_number, number, sizeof(s_ctx.peer_number) - 1u);
    prvResolvePeerName(s_ctx.peer_number);
    s_ctx.is_mt       = 0u;
    s_ctx.call_secs   = 0u;
    s_ctx.ring_secs   = 0u;
    s_ctx.mute        = 0u;
    s_ctx.dtmf_buf[0] = '\0';
    s_ctx.state       = (is_sos != 0u) ? TPHONE_STATE_SOS : TPHONE_STATE_CALLING;
    s_ctx.ims_managed = (bw_modem_ims_dial(s_ctx.peer_number, is_sos) == 0) ? 1u : 0u;
    tphone_eventbus_post(TPHONE_EVT_CALL_STATE, (uint32_t)s_ctx.state, s_ctx.peer_number);
}

void bw_call_on_ims_incoming(const char *number)
{
    const char *num = (number != NULL && number[0] != '\0') ? number : "13800138000";
    if (s_ctx.state != TPHONE_STATE_IDLE) {
        return;
    }
    memset(s_ctx.peer_number, 0, sizeof(s_ctx.peer_number));
    strncpy(s_ctx.peer_number, num, sizeof(s_ctx.peer_number) - 1u);
    prvResolvePeerName(s_ctx.peer_number);
    s_ctx.is_mt       = 1u;
    s_ctx.ims_managed = 1u;
    s_ctx.call_secs   = 0u;
    s_ctx.ring_secs   = 0u;
    s_ctx.mute        = 0u;
    s_ctx.dtmf_buf[0] = '\0';
    s_ctx.state       = TPHONE_STATE_INCOMING;
    tphone_eventbus_post(TPHONE_EVT_INCOMING_CALL, (uint32_t)s_ctx.state, s_ctx.peer_number);
}

void bw_call_on_ims_connected(void)
{
    if (s_ctx.state == TPHONE_STATE_CALLING || s_ctx.state == TPHONE_STATE_INCOMING ||
        s_ctx.state == TPHONE_STATE_SOS) {
        if (s_ctx.state != TPHONE_STATE_SOS) {
            s_ctx.state = TPHONE_STATE_IN_CALL;
        }
        s_ctx.call_secs = 0u;
        tphone_eventbus_post(TPHONE_EVT_CALL_STATE, (uint32_t)s_ctx.state, s_ctx.peer_number);
    }
}

void bw_call_on_ims_ended(void)
{
    if (s_ctx.state != TPHONE_STATE_IDLE) {
        s_ctx.ims_managed = 0u;
        bw_call_hangup();
    }
}

void bw_call_inject_incoming(const char *number)
{
    const char *num = (number != NULL && number[0] != '\0') ? number : "13800138000";
    if (s_ctx.state != TPHONE_STATE_IDLE) {
        return;
    }
    if (bw_modem_ims_trigger_sim_mt(num) == 0) {
        return;
    }
    bw_call_on_ims_incoming(num);
}

void bw_call_answer(void)
{
    if (s_ctx.state != TPHONE_STATE_INCOMING) {
        return;
    }
    s_ctx.state     = TPHONE_STATE_IN_CALL;
    s_ctx.call_secs = 0u;
    s_ctx.offhook   = 1u;
    (void)bw_modem_ims_answer();
    tphone_eventbus_post(TPHONE_EVT_CALL_STATE, (uint32_t)s_ctx.state, s_ctx.peer_number);
}

void bw_call_hangup(void)
{
    if (s_ctx.state == TPHONE_STATE_IDLE) {
        return;
    }
    if (s_ctx.ims_managed != 0u) {
        (void)bw_modem_ims_hangup();
    }
    if (s_ctx.peer_number[0] != '\0') {
        bw_cl_type_t log_type = BW_CL_DIALED;
        if (s_ctx.is_mt != 0u) {
            log_type = (s_ctx.state == TPHONE_STATE_INCOMING) ? BW_CL_MISSED : BW_CL_RECEIVED;
        }
        bw_cl_add(log_type, s_ctx.peer_number, s_ctx.uptime_secs, s_ctx.call_secs);
    }

    s_ctx.state       = TPHONE_STATE_IDLE;
    s_ctx.is_mt       = 0u;
    s_ctx.ims_managed = 0u;
    s_ctx.call_secs   = 0u;
    s_ctx.ring_secs   = 0u;
    s_ctx.mute        = 0u;
    s_ctx.peer_number[0] = '\0';
    s_ctx.peer_name[0]   = '\0';
    s_ctx.dtmf_buf[0]    = '\0';
    tphone_eventbus_post(TPHONE_EVT_CALL_STATE, (uint32_t)s_ctx.state, NULL);
}

void bw_call_send_dtmf(char digit)
{
    size_t len;
    if (s_ctx.state != TPHONE_STATE_IN_CALL && s_ctx.state != TPHONE_STATE_SOS) {
        return;
    }
    len = strlen(s_ctx.dtmf_buf);
    if (len + 1u >= sizeof(s_ctx.dtmf_buf)) {
        memmove(s_ctx.dtmf_buf, s_ctx.dtmf_buf + 1u, len);
        len--;
    }
    s_ctx.dtmf_buf[len]      = digit;
    s_ctx.dtmf_buf[len + 1u] = '\0';
    (void)bw_modem_ims_dtmf(digit);
    tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

void bw_call_toggle_hf(void)
{
    s_ctx.handsfree = (uint8_t)(s_ctx.handsfree == 0u);
    tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

void bw_call_toggle_mute(void)
{
    s_ctx.mute = (uint8_t)(s_ctx.mute == 0u);
    tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

void bw_call_toggle_hook(void)
{
    s_ctx.offhook = (uint8_t)(s_ctx.offhook == 0u);
    if (s_ctx.offhook != 0u && s_ctx.state == TPHONE_STATE_INCOMING) {
        bw_call_answer();
        return;
    }
    if (s_ctx.offhook == 0u && s_ctx.state != TPHONE_STATE_IDLE) {
        bw_call_hangup();
        return;
    }
    tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

void bw_call_vol_delta(int delta)
{
    int v = (int)s_ctx.vol + delta;
    if (v < 0) v = 0;
    if (v > 10) v = 10;
    s_ctx.vol = (uint8_t)v;
    tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

void bw_call_set_wifi(uint8_t on)
{
    s_ctx.wifi_on = (on != 0u) ? 1u : 0u;
    tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

void bw_call_set_last_key(uint16_t keycode)
{
    s_ctx.last_key = keycode;
}

void bw_call_sync_dial_buf(const char *digits)
{
    if (s_ctx.state == TPHONE_STATE_IDLE || s_ctx.state == TPHONE_STATE_DIALING) {
        memset(s_ctx.peer_number, 0, sizeof(s_ctx.peer_number));
        if (digits != NULL && digits[0] != '\0') {
            strncpy(s_ctx.peer_number, digits, sizeof(s_ctx.peer_number) - 1u);
            s_ctx.state = TPHONE_STATE_DIALING;
        } else {
            s_ctx.state = TPHONE_STATE_IDLE;
        }
    }
}

const bw_call_ctx_t *bw_call_get_ctx(void)
{
    return &s_ctx;
}

void tphone_app_get_status(tphone_ui_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->state     = s_ctx.state;
    out->handsfree = s_ctx.handsfree;
    out->mute      = s_ctx.mute;
    out->wifi_on   = s_ctx.wifi_on;
    out->vol       = s_ctx.vol;
    out->offhook   = s_ctx.offhook;
    out->last_key  = s_ctx.last_key;
    out->call_secs = s_ctx.call_secs;
    snprintf(out->dial_buf, sizeof(out->dial_buf), "%s", s_ctx.peer_number);
}
