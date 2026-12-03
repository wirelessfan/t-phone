/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : record.c
Description : AP diagnostic record formatting.
History:
***************************************************************************/

#include "ap_diag/record.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "ap_diag/pagebuf.h"
#include "ap_diag/pools.h"
#include "usb_diag.h"

extern volatile uint32_t ulPortInterruptNesting;

int ap_diag_record_emit(const ap_diag_record_desc_t *desc, const void *record)
{
    ap_diag_pagebuf_t *pagebuf;
    ap_diag_page_meta_t meta;
    uint8_t *payload;
    UBaseType_t saved_interrupt_mask = 0U;
    uint32_t in_isr;
    int rc;

    if ((desc == NULL) || (record == NULL) || (desc->record_size == 0U))
    {
        return -1;
    }

    in_isr = (ulPortInterruptNesting != 0UL) ? 1U : 0U;
    if (in_isr != 0U)
    {
        portASSERT_IF_INTERRUPT_PRIORITY_INVALID();
    }

    ap_diag_pools_init();
    pagebuf = ap_diag_pool_cps_msg();
    if (pagebuf == NULL)
    {
        return -2;
    }

    meta.domain = AP_DIAG_DOMAIN_MSG;
    meta.schema = desc->schema;
    meta.object = desc->object;
    meta.frame_flags = desc->frame_flags;
    meta.frame_type = USB_DIAG_V1_TYPE_EVENT;
    meta.frame_version = desc->frame_version;
    meta.transport_flags = 0U;
    meta.session_id = 0U;
    meta.frame_seq = 0U;

    if (in_isr != 0U)
    {
        saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
    }
    else
    {
        taskENTER_CRITICAL();
    }

    payload = ap_diag_pagebuf_reserve_ex(pagebuf, &meta, desc->record_size);
    if (payload == NULL)
    {
        if (in_isr != 0U)
        {
            taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
        }
        else
        {
            taskEXIT_CRITICAL();
        }
        return -3;
    }

    memcpy(payload, record, desc->record_size);
    rc = ap_diag_pagebuf_commit(pagebuf, desc->record_size);
    if (rc == 0)
    {
        rc = ap_diag_pagebuf_seal(pagebuf);
    }

    if (in_isr != 0U)
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
    }
    else
    {
        taskEXIT_CRITICAL();
    }

    if (rc == 0)
    {
        usb_diag_kick();
    }

    return rc;
}
