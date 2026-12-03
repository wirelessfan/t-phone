/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_test.c
Description : USB diagnostic test commands.
History:
***************************************************************************/

#include "usb_diag_test.h"

#if defined(ENABLE_U560_TEST_FRAMEWORK) && (ENABLE_U560_TEST_FRAMEWORK == 1)

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "ap_diag/pagebuf.h"
#include "ap_diag/pools.h"
#include "usb_diag.h"
#include "usb_diag_protocol.h"
#include "u560_test_framework.h"

static uint8_t s_test_initialized;
static uint32_t s_last_request_id;
static uint16_t s_last_event_cmd;
static char s_last_event_text[160];
static uint32_t s_probe_event_id;

static void usb_diag_test_set_event(uint16_t cmd, uint32_t request_id, const char *text)
{
    s_last_event_cmd = cmd;
    s_last_request_id = request_id;
    if (text == NULL)
    {
        s_last_event_text[0] = '\0';
        return;
    }
    (void)snprintf(s_last_event_text, sizeof(s_last_event_text), "%s", text);
}

void usb_diag_test_init(void)
{
    if (s_test_initialized != 0U)
    {
        return;
    }

    (void)u560_test_framework_init();
    s_last_request_id = 0U;
    s_last_event_cmd = USB_DIAG_TEST_EVT_ACK;
    s_last_event_text[0] = '\0';
    s_probe_event_id = 0U;
    s_test_initialized = 1U;
}

int usb_diag_test_emit_event(uint16_t cmd,
                             uint32_t request_id,
                             uint16_t message_flags,
                             uint16_t frame_flags,
                             const char *text)
{
    ap_diag_pagebuf_t *pagebuf;
    ap_diag_page_meta_t meta;
    usb_diag_test_msg_v1_t *msg;
    uint8_t *payload;
    size_t text_len = 0U;
    uint32_t payload_len;
    int rc;

    if (text != NULL)
    {
        text_len = strlen(text);
        if (text_len > 192U)
        {
            text_len = 192U;
        }
    }

    payload_len = (uint32_t)(sizeof(*msg) + text_len);
    ap_diag_pools_init();
    pagebuf = ap_diag_pool_cps_msg();
    if (pagebuf == NULL)
    {
        return -1;
    }

    meta.domain = AP_DIAG_DOMAIN_MSG;
    meta.schema = USB_DIAG_TEST_SCHEMA_V1;
    meta.object = USB_DIAG_TEST_OBJECT;
    meta.frame_flags = frame_flags;
    meta.frame_type = USB_DIAG_V1_TYPE_EVENT;
    meta.frame_version = 1U;
    meta.transport_flags = 0U;
    meta.session_id = 0U;
    meta.frame_seq = 0U;

    taskENTER_CRITICAL();
    payload = ap_diag_pagebuf_reserve_ex(pagebuf, &meta, payload_len);
    if (payload == NULL)
    {
        taskEXIT_CRITICAL();
        return -2;
    }

    msg = (usb_diag_test_msg_v1_t *)payload;
    msg->cmd = cmd;
    msg->flags = message_flags;
    msg->request_id = request_id;
    msg->payload_len = (uint32_t)text_len;
    if (text_len != 0U)
    {
        memcpy(payload + sizeof(*msg), text, text_len);
    }

    rc = ap_diag_pagebuf_commit(pagebuf, payload_len);
    if (rc == 0)
    {
        rc = ap_diag_pagebuf_seal(pagebuf);
    }
    taskEXIT_CRITICAL();

    if (rc == 0)
    {
        usb_diag_kick();
    }

    return rc;
}

int usb_diag_test_emit_probe(uint32_t *event_id)
{
    ap_diag_pagebuf_t *pagebuf;
    usb_diag_test_probe_record_t record;
    uint32_t id;
    int rc;

    usb_diag_test_init();
    id = ++s_probe_event_id;
    if (id == 0U)
    {
        id = ++s_probe_event_id;
    }

    record.timestamp_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
    record.request_id = id;
    record.probe_id = id;
    record.ext_para0 = 0x1234;
    record.ext_para1 = 0xdcba9870;
    ap_diag_pools_init();
    pagebuf = ap_diag_pool_cps_msg();
    if (pagebuf == NULL)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    record.ready_pages = ap_diag_pagebuf_ready_count(pagebuf);
    record.free_bytes = ap_diag_pagebuf_free_space(pagebuf);
    taskEXIT_CRITICAL();
    record.event = USB_DIAG_TEST_EVT_STEP;
    record.flags = USB_DIAG_V1_FLAG_NONE;
    rc = AP_DIAG_EMIT(USB_DIAG_TEST_PROBE_RECORD, &record);
    if ((rc == 0) && (event_id != NULL))
    {
        *event_id = id;
    }

    return rc;
}

int usb_diag_test_handle_cmd(const uint8_t *payload, size_t payload_len)
{
    int rc;
    const usb_diag_test_msg_v1_t *msg;
    const uint8_t *body;
    size_t body_len;

    usb_diag_test_init();

    if ((payload == NULL) || (payload_len < sizeof(usb_diag_test_msg_v1_t)))
    {
        usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, 0U, "invalid test payload");
        return -1;
    }

    msg = (const usb_diag_test_msg_v1_t *)payload;
    body = payload + sizeof(*msg);
    body_len = payload_len - sizeof(*msg);
    s_last_request_id = msg->request_id;

    switch (msg->cmd)
    {
        case USB_DIAG_TEST_CMD_PLAN_BEGIN:
            rc = u560_test_framework_plan_begin((size_t)msg->payload_len);
            if (rc != 0)
            {
                usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, msg->request_id, "plan begin failed");
                return rc;
            }
            if (body_len != 0U)
            {
                rc = u560_test_framework_plan_append(body, body_len);
                if (rc != 0)
                {
                    u560_test_framework_abort();
                    usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, msg->request_id, "plan first chunk failed");
                    return rc;
                }
            }
            usb_diag_test_set_event(USB_DIAG_TEST_EVT_ACK, msg->request_id, "plan begin ok");
            return 0;

        case USB_DIAG_TEST_CMD_PLAN_CHUNK:
            rc = u560_test_framework_plan_append(body, body_len);
            if (rc != 0)
            {
                usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, msg->request_id, "plan chunk failed");
                return rc;
            }
            usb_diag_test_set_event(USB_DIAG_TEST_EVT_ACK, msg->request_id, "plan chunk ok");
            return 0;

        case USB_DIAG_TEST_CMD_PLAN_END:
            rc = u560_test_framework_plan_end();
            if (rc != 0)
            {
                usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, msg->request_id, "plan end failed");
                return rc;
            }
            usb_diag_test_set_event(USB_DIAG_TEST_EVT_ACK, msg->request_id, "plan end ok");
            return 0;

        case USB_DIAG_TEST_CMD_RUN:
            rc = u560_test_framework_run_once();
            usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, msg->request_id, u560_test_framework_last_result());
            return rc;

        case USB_DIAG_TEST_CMD_ABORT:
            u560_test_framework_abort();
            usb_diag_test_set_event(USB_DIAG_TEST_EVT_ACK, msg->request_id, "plan aborted");
            return 0;

        default:
            usb_diag_test_set_event(USB_DIAG_TEST_EVT_RESULT, msg->request_id, "unsupported test cmd");
            return -2;
    }
}

uint32_t usb_diag_test_last_request_id(void)
{
    return s_last_request_id;
}

uint16_t usb_diag_test_last_event_cmd(void)
{
    return s_last_event_cmd;
}

const char *usb_diag_test_last_event_text(void)
{
    return s_last_event_text;
}

#else

static const char s_test_disabled_text[] = "diagnostic test framework disabled";

void usb_diag_test_init(void)
{
}

int usb_diag_test_handle_cmd(const uint8_t *payload, size_t payload_len)
{
    (void)payload;
    (void)payload_len;
    return -1;
}

int usb_diag_test_emit_event(uint16_t cmd,
                             uint32_t request_id,
                             uint16_t message_flags,
                             uint16_t frame_flags,
                             const char *text)
{
    (void)cmd;
    (void)request_id;
    (void)message_flags;
    (void)frame_flags;
    (void)text;
    return -1;
}

int usb_diag_test_emit_probe(uint32_t *event_id)
{
    if (event_id != NULL)
    {
        *event_id = 0U;
    }
    return -1;
}

uint32_t usb_diag_test_last_request_id(void)
{
    return 0U;
}

uint16_t usb_diag_test_last_event_cmd(void)
{
    return USB_DIAG_TEST_EVT_RESULT;
}

const char *usb_diag_test_last_event_text(void)
{
    return s_test_disabled_text;
}

#endif
