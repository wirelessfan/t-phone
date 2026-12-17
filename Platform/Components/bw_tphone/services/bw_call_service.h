/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_call_service.h
Description : Call state machine and audio/radio state for U560 T-Phone.
***************************************************************************/
#ifndef BW_CALL_SERVICE_H
#define BW_CALL_SERVICE_H

#include "tphone_app.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    tphone_call_state_t state;
    uint8_t  is_mt;
    uint8_t  ims_managed;
    uint8_t  handsfree;
    uint8_t  mute;
    uint8_t  wifi_on;
    uint8_t  vol;
    uint8_t  offhook;
    uint16_t last_key;
    uint32_t call_secs;
    uint32_t ring_secs;
    uint32_t uptime_secs;
    char     peer_number[32];
    char     peer_name[40];
    char     dtmf_buf[16];
} bw_call_ctx_t;

void bw_call_init(void);
void bw_call_tick_1s(uint32_t uptime_secs);

void bw_call_dial(const char *number, uint8_t is_sos);
void bw_call_inject_incoming(const char *number);
void bw_call_answer(void);
void bw_call_hangup(void);
void bw_call_send_dtmf(char digit);

void bw_call_on_ims_incoming(const char *number);
void bw_call_on_ims_connected(void);
void bw_call_on_ims_ended(void);

void bw_call_toggle_hf(void);
void bw_call_toggle_mute(void);
void bw_call_toggle_hook(void);
void bw_call_vol_delta(int delta);
void bw_call_set_wifi(uint8_t on);
void bw_call_set_last_key(uint16_t keycode);
void bw_call_sync_dial_buf(const char *digits);

const bw_call_ctx_t *bw_call_get_ctx(void);

#ifdef __cplusplus
}
#endif

#endif /* BW_CALL_SERVICE_H */
