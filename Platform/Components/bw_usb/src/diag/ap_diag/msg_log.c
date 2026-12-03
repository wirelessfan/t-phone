/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_log.c
Description : AP diagnostic log messages.
History:
***************************************************************************/

#include "ap_diag/msg_log.h"

#include <string.h>

#include "usb_diag_protocol.h"

int ap_diag_msg_log_append(ap_diag_pagebuf_t *pagebuf,
                           const char *text,
                           uint32_t text_len,
                           uint32_t total_entry_count,
                           uint32_t drop_entry_count)
{
    ap_diag_page_meta_t meta;
    usb_diag_aplog_counted_text_v2_t header;
    uint8_t *dst;
    uint32_t payload_len;

    if ((pagebuf == NULL) || ((text == NULL) && (text_len != 0U)))
    {
        return -1;
    }

    if (text_len == 0U)
    {
        return 0;
    }

    payload_len = (uint32_t)sizeof(header) + text_len;
    meta = ap_diag_msg_page_meta(AP_DIAG_MSG_KIND_LOG,
                                 USB_DIAG_SCHEMA_APLOG_COUNTED_TEXT_V1,
                                 USB_DIAG_V1_OBJ_TEXT,
                                 USB_DIAG_V1_FLAG_NONE);
    meta.frame_type = USB_DIAG_V1_TYPE_EVENT;

    dst = ap_diag_pagebuf_reserve_ex(pagebuf,
                                     &meta,
                                     payload_len);
    if (dst == NULL)
    {
        return -2;
    }

    header.magic = USB_DIAG_APLOG_COUNTED_MAGIC;
    header.version = USB_DIAG_APLOG_COUNTED_VERSION_V2;
    header.header_len = (uint16_t)sizeof(header);
    header.text_len = (uint16_t)text_len;
    header.total_entry_count = (uint16_t)total_entry_count;
    header.drop_entry_count = (uint16_t)drop_entry_count;
    memcpy(dst, &header, sizeof(header));
    if (text_len != 0U)
    {
        memcpy(dst + sizeof(header), text, text_len);
    }

    return ap_diag_pagebuf_commit(pagebuf, payload_len);
}
