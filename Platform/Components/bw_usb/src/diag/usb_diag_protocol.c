/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_diag_protocol.c
Description : USB diagnostic protocol definitions.
History:
***************************************************************************/

#include "usb_diag_protocol.h"

#include <stddef.h>

uint32_t usb_diag_crc32(const void *data, size_t len, uint32_t seed)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = seed ^ 0xFFFFFFFFU;
    size_t i;
    uint32_t bit;

    if ((data == NULL) && (len != 0U))
    {
        return 0U;
    }

    for (i = 0U; i < len; i++)
    {
        crc ^= (uint32_t)p[i];
        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 1U) != 0U)
            {
                crc = (crc >> 1) ^ 0xEDB88320U;
            }
            else
            {
                crc >>= 1;
            }
        }
    }

    return crc ^ 0xFFFFFFFFU;
}

void usb_diag_v1_fill_header(usb_diag_v1_frame_header_t *header,
                             uint8_t type,
                             uint16_t object,
                             uint16_t schema,
                             uint16_t flags,
                             uint32_t session_id,
                             uint32_t seq,
                             uint32_t payload_len,
                             uint32_t payload_crc32)
{
    if (header == NULL)
    {
        return;
    }

    header->magic = USB_DIAG_V1_MAGIC;
    header->version = USB_DIAG_V1_VERSION;
    header->type = type;
    header->header_len = USB_DIAG_V1_HEADER_LEN;
    header->flags = flags;
    header->object = object;
    header->schema = schema;
    header->reserved = 0U;
    header->session_id = session_id;
    header->seq = seq;
    header->payload_len = payload_len;
    header->payload_crc32 = payload_crc32;
}

int usb_diag_v1_validate_header(const usb_diag_v1_frame_header_t *header,
                                uint32_t max_payload_len)
{
    if (header == NULL)
    {
        return -1;
    }
    if (header->magic != USB_DIAG_V1_MAGIC)
    {
        return -2;
    }
    if ((header->version != USB_DIAG_V1_VERSION) ||
        (header->header_len != USB_DIAG_V1_HEADER_LEN))
    {
        return -3;
    }
    if (header->payload_len > max_payload_len)
    {
        return -4;
    }

    return 0;
}

void usb_diag_v2_fill_header(usb_diag_v2_frame_header_t *header,
                             uint8_t type,
                             uint16_t object,
                             uint16_t schema,
                             uint16_t payload_len)
{
    if (header == NULL)
    {
        return;
    }

    header->magic = USB_DIAG_V1_MAGIC;
    header->version = USB_DIAG_V2_VERSION;
    header->type = type;
    header->object = object;
    header->schema = schema;
    header->payload_len = payload_len;
}
