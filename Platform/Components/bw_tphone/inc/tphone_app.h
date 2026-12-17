/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_app.h
Description : U560 T-Phone LVGL application, UI and CLI public interfaces.
***************************************************************************/
#ifndef TPHONE_APP_H
#define TPHONE_APP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TPHONE_STATE_IDLE = 0,
    TPHONE_STATE_DIALING,
    TPHONE_STATE_CALLING,
    TPHONE_STATE_INCOMING,
    TPHONE_STATE_IN_CALL,
    TPHONE_STATE_SOS
} tphone_call_state_t;

typedef struct {
    tphone_call_state_t state;
    uint8_t  handsfree;
    uint8_t  mute;
    uint8_t  wifi_on;
    uint8_t  vol;
    uint8_t  offhook;
    uint16_t last_key;
    uint32_t call_secs;
    char     dial_buf[32];
} tphone_ui_status_t;

void tphone_app_start(void);
void tphone_cli_register(void);
void tphone_app_get_status(tphone_ui_status_t *out);
void tphone_app_inject_key(uint16_t keycode, uint8_t pressed);
void tphone_app_inject_dial(const char *digits);

#ifdef __cplusplus
}
#endif

#endif /* TPHONE_APP_H */
