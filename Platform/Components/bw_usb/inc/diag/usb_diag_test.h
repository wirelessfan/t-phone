/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_test.h
Description : USB diagnostic test commands.
History:
***************************************************************************/

#ifndef U560_USB_DIAG_TEST_H
#define U560_USB_DIAG_TEST_H

#include <stddef.h>
#include <stdint.h>

#include "ap_diag/record.h"

#define USB_DIAG_TEST_OBJECT         0x0100U
#define USB_DIAG_TEST_SCHEMA_V1      1U
#define USB_DIAG_TEST_SCHEMA_RECORD_V2 2U

typedef enum
{
    USB_DIAG_TEST_CMD_PLAN_BEGIN = 1U,
    USB_DIAG_TEST_CMD_PLAN_CHUNK = 2U,
    USB_DIAG_TEST_CMD_PLAN_END = 3U,
    USB_DIAG_TEST_CMD_RUN = 4U,
    USB_DIAG_TEST_CMD_ABORT = 5U,

    USB_DIAG_TEST_EVT_ACK = 0x80U,
    USB_DIAG_TEST_EVT_LOG = 0x81U,
    USB_DIAG_TEST_EVT_CASE_BEGIN = 0x82U,
    USB_DIAG_TEST_EVT_CASE_END = 0x83U,
    USB_DIAG_TEST_EVT_STEP = 0x84U,
    USB_DIAG_TEST_EVT_RESULT = 0x85U
} usb_diag_test_cmd_t;

typedef struct __attribute__((packed))
{
    uint16_t cmd;
    uint16_t flags;
    uint32_t request_id;
    uint32_t payload_len;
} usb_diag_test_msg_v1_t;

/* Fixed-size schema example emitted by the apdiag-test CLI probe. */
typedef struct __attribute__((packed))
{
    uint32_t timestamp_ms;
    uint32_t request_id;
    uint32_t probe_id;
    uint32_t ready_pages;
    uint32_t free_bytes;
    uint16_t event;
    uint16_t flags;

    uint32_t ext_para0; /* apdiag:summary=%x */
    uint32_t ext_para1; /* apdiag:summary=%u */
} usb_diag_test_probe_record_t;

AP_DIAG_SCHEMA_V2(USB_DIAG_TEST_PROBE_RECORD,
                   usb_diag_test_probe_record_t,
                   USB_DIAG_TEST_OBJECT,
                   USB_DIAG_TEST_SCHEMA_RECORD_V2);

void usb_diag_test_init(void);
int usb_diag_test_handle_cmd(const uint8_t *payload, size_t payload_len);
int usb_diag_test_emit_event(uint16_t cmd,
                             uint32_t request_id,
                             uint16_t message_flags,
                             uint16_t frame_flags,
                             const char *text);
int usb_diag_test_emit_probe(uint32_t *event_id);
uint32_t usb_diag_test_last_request_id(void);
uint16_t usb_diag_test_last_event_cmd(void);
const char *usb_diag_test_last_event_text(void);

#endif /* U560_USB_DIAG_TEST_H */
