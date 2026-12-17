/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_eventbus.c
Description : Thread-safe FreeRTOS-queue backed event bus for T-Phone MMI.
***************************************************************************/

#include "tphone_eventbus.h"

#include "FreeRTOS.h"
#include "queue.h"
#include <string.h>

#define TPHONE_EVENTBUS_QUEUE_LEN 24u

static QueueHandle_t       s_evt_q = NULL;
static tphone_event_sink_t s_sink  = NULL;

void tphone_eventbus_init(tphone_event_sink_t sink)
{
    s_sink = sink;
    if (s_evt_q == NULL) {
        s_evt_q = xQueueCreate(TPHONE_EVENTBUS_QUEUE_LEN, sizeof(tphone_event_t));
    }
}

int tphone_eventbus_post(tphone_event_id_t id, uint32_t u32, const char *text)
{
    tphone_event_t ev;

    if (s_evt_q == NULL || id == TPHONE_EVT_NONE) {
        return -1;
    }

    memset(&ev, 0, sizeof(ev));
    ev.id  = id;
    ev.u32 = u32;
    if (text != NULL) {
        strncpy(ev.text, text, sizeof(ev.text) - 1u);
        ev.text[sizeof(ev.text) - 1u] = '\0';
    }

    return (xQueueSend(s_evt_q, &ev, 0u) == pdPASS) ? 0 : -1;
}

int tphone_eventbus_dispatch_pending(void)
{
    tphone_event_t ev;
    int dispatched = 0;

    if (s_evt_q == NULL || s_sink == NULL) {
        return 0;
    }
    while (xQueueReceive(s_evt_q, &ev, 0u) == pdPASS) {
        s_sink(&ev);
        dispatched++;
    }
    return dispatched;
}
