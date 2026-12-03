/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_common.h
Description : Shared metadata for AP diagnostic messages.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_MSG_COMMON_H
#define U560_AP_DIAG_MSG_COMMON_H

#include <stdint.h>

#include "ap_diag/pagebuf.h"
#include "usb_diag_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    AP_DIAG_MSG_KIND_CTRL = AP_DIAG_DOMAIN_MSG,
    AP_DIAG_MSG_KIND_LOG = AP_DIAG_DOMAIN_LOG,
    AP_DIAG_MSG_KIND_WIFI_SDIO = AP_DIAG_DOMAIN_WIFI_SDIO,
    AP_DIAG_MSG_KIND_PS = AP_DIAG_DOMAIN_PS,
    AP_DIAG_MSG_KIND_GNSS = AP_DIAG_DOMAIN_GNSS
} ap_diag_msg_kind_t;

typedef enum
{
    AP_DIAG_MSG_LEVEL_DEBUG = 0U,
    AP_DIAG_MSG_LEVEL_INFO = 1U,
    AP_DIAG_MSG_LEVEL_WARN = 2U,
    AP_DIAG_MSG_LEVEL_ERROR = 3U
} ap_diag_msg_level_t;

static inline ap_diag_page_meta_t ap_diag_msg_page_meta(ap_diag_msg_kind_t kind,
                                                        uint16_t schema,
                                                        uint16_t object,
                                                        uint16_t frame_flags)
{
    ap_diag_page_meta_t meta;

    meta.domain = (ap_diag_domain_t)kind;
    meta.schema = schema;
    meta.object = object;
    meta.frame_flags = frame_flags;
    meta.frame_type = USB_DIAG_V1_TYPE_EVENT;
    meta.frame_version = 1U;
    meta.transport_flags = 0U;
    meta.session_id = 0U;
    meta.frame_seq = 0U;
    return meta;
}

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_MSG_COMMON_H */
