/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_eventbus.h
Description : Thread-safe event bus for U560 T-Phone MMI.
***************************************************************************/
#ifndef TPHONE_EVENTBUS_H
#define TPHONE_EVENTBUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TPHONE_EVT_NONE = 0,
    TPHONE_EVT_TICK_1S,
    TPHONE_EVT_CALL_STATE,
    TPHONE_EVT_INCOMING_CALL,
    TPHONE_EVT_SMS_RX,
    TPHONE_EVT_PB_CHANGED,
    TPHONE_EVT_CL_CHANGED,
    TPHONE_EVT_SMS_CHANGED,
    TPHONE_EVT_SYS_CHANGED,
    TPHONE_EVT_MODEM_IMS
} tphone_event_id_t;

typedef struct {
    tphone_event_id_t id;
    uint32_t          u32;
    char              text[48];
} tphone_event_t;

typedef void (*tphone_event_sink_t)(const tphone_event_t *ev);

void tphone_eventbus_init(tphone_event_sink_t sink);
int  tphone_eventbus_post(tphone_event_id_t id, uint32_t u32, const char *text);
int  tphone_eventbus_dispatch_pending(void);

#ifdef __cplusplus
}
#endif

#endif /* TPHONE_EVENTBUS_H */
