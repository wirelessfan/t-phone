/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : msg_gnss.c
Description : GNSS diagnostic messages.
History:
***************************************************************************/

#include "ap_diag/msg_gnss.h"

#include <string.h>

#include "ap_diag/log_src_filter.h"
#include "usb_diag_protocol.h"

static int ap_diag_msg_write_blob(ap_diag_pagebuf_t *pagebuf,
                                  const ap_diag_page_meta_t *meta,
                                  const void *blob,
                                  uint32_t blob_len)
{
    uint8_t *dst;

    if ((pagebuf == NULL) || ((blob == NULL) && (blob_len != 0U)))
    {
        return -1;
    }

    dst = ap_diag_pagebuf_reserve_ex(pagebuf, meta, blob_len);
    if (dst == NULL)
    {
        return -2;
    }

    if (blob_len != 0U)
    {
        memcpy(dst, blob, blob_len);
    }

    return ap_diag_pagebuf_commit(pagebuf, blob_len);
}

int ap_diag_msg_gnss_emit(ap_diag_pagebuf_t *pagebuf, const ap_diag_gnss_msg_t *msg)
{
    ap_diag_page_meta_t meta = ap_diag_msg_page_meta(AP_DIAG_MSG_KIND_GNSS,
                                                     1U,
                                                     USB_DIAG_V1_OBJ_CONTROL,
                                                     USB_DIAG_V1_FLAG_NONE);

    if (ap_diag_log_src_filter_gnss_enabled() == 0U)
    {
        return 0;
    }

    return ap_diag_msg_write_blob(pagebuf, &meta, msg, (uint32_t)sizeof(*msg));
}
