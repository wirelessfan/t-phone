/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_test.c
Description : USB diagnostic test commands.
History:
***************************************************************************/

#include "usb_diag_test.h"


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

