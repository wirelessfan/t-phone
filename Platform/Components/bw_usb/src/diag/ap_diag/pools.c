/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : pools.c
Description : Buffer pools for AP diagnostic streams.
History:
***************************************************************************/

#include "ap_diag/pools.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "usb_diag_protocol.h"

static uint8_t s_ap_log_storage[AP_DIAG_POOL_AP_LOG_PAGE_SIZE * AP_DIAG_POOL_AP_LOG_PAGE_COUNT]
    __attribute__((aligned(64)));
static uint8_t s_cps_msg_storage[AP_DIAG_POOL_CPS_MSG_PAGE_SIZE * AP_DIAG_POOL_CPS_MSG_PAGE_COUNT]
    __attribute__((aligned(32)));
static uint8_t s_bulk_storage[AP_DIAG_POOL_BULK_PAGE_SIZE * AP_DIAG_POOL_BULK_PAGE_COUNT]
    __attribute__((aligned(32)));

static ap_diag_pagebuf_t s_ap_log_pagebuf;
static ap_diag_pagebuf_t s_cps_msg_pagebuf;
static ap_diag_pagebuf_t s_bulk_pagebuf;
static volatile uint32_t s_pools_initialized;
static volatile uint32_t s_cps_msg_enabled = AP_DIAG_POOL_CPS_MSG_DEFAULT_ENABLED;

extern volatile uint32_t ulPortInterruptNesting;

static void ap_diag_pool_init_one(ap_diag_pagebuf_t *pagebuf,
                                  uint8_t *storage,
                                  uint32_t storage_size,
                                  uint16_t page_size,
                                  uint16_t payload_offset,
                                  uint16_t page_count,
                                  ap_diag_domain_t domain,
                                  uint16_t schema,
                                  uint16_t object,
                                  uint16_t frame_flags,
                                  uint32_t flags)
{
    ap_diag_pagebuf_cfg_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    cfg.storage = storage;
    cfg.storage_size = storage_size;
    cfg.page_size = page_size;
    cfg.payload_offset = payload_offset;
    cfg.page_count = page_count;
    cfg.flags = flags;
    cfg.default_meta.domain = domain;
    cfg.default_meta.schema = schema;
    cfg.default_meta.object = object;
    cfg.default_meta.frame_flags = frame_flags;
    cfg.default_meta.frame_type = USB_DIAG_V1_TYPE_EVENT;
    cfg.default_meta.frame_version = 1U;
    cfg.default_meta.transport_flags = 0U;
    cfg.default_meta.session_id = 0U;
    cfg.default_meta.frame_seq = 0U;
    (void)ap_diag_pagebuf_init(pagebuf, &cfg);
}

void ap_diag_pools_init(void)
{
    UBaseType_t saved_interrupt_mask = 0U;
    uint32_t in_isr;

    if (s_pools_initialized != 0U)
    {
        return;
    }

    in_isr = (ulPortInterruptNesting != 0UL) ? 1U : 0U;
    if (in_isr != 0U)
    {
        portASSERT_IF_INTERRUPT_PRIORITY_INVALID();
        saved_interrupt_mask = taskENTER_CRITICAL_FROM_ISR();
    }
    else
    {
        taskENTER_CRITICAL();
    }

    if (s_pools_initialized != 0U)
    {
        if (in_isr != 0U)
        {
            taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
        }
        else
        {
            taskEXIT_CRITICAL();
        }
        return;
    }

    ap_diag_pool_init_one(&s_ap_log_pagebuf,
                          &s_ap_log_storage[0],
                          (uint32_t)sizeof(s_ap_log_storage),
                          AP_DIAG_POOL_AP_LOG_PAGE_SIZE,
                          USB_DIAG_V1_PAGE_HEADER_LEN,
                          AP_DIAG_POOL_AP_LOG_PAGE_COUNT,
                          AP_DIAG_DOMAIN_LOG,
                          USB_DIAG_SCHEMA_APLOG_RAW_TEXT_V1,
                          USB_DIAG_V1_OBJ_TEXT,
                          USB_DIAG_V1_FLAG_NONE,
                          AP_DIAG_PAGEBUF_FLAG_OVERWRITE_OLDEST |
                          AP_DIAG_PAGEBUF_FLAG_RETAIN_HISTORY);

    ap_diag_pool_init_one(&s_cps_msg_pagebuf,
                          &s_cps_msg_storage[0],
                          (uint32_t)sizeof(s_cps_msg_storage),
                          AP_DIAG_POOL_CPS_MSG_PAGE_SIZE,
                          0U,
                          AP_DIAG_POOL_CPS_MSG_PAGE_COUNT,
                          AP_DIAG_DOMAIN_MSG,
                          1U,
                          USB_DIAG_V1_OBJ_CONTROL,
                          USB_DIAG_V1_FLAG_NONE,
                          AP_DIAG_PAGEBUF_FLAG_OVERWRITE_OLDEST);

    ap_diag_pool_init_one(&s_bulk_pagebuf,
                          &s_bulk_storage[0],
                          (uint32_t)sizeof(s_bulk_storage),
                          AP_DIAG_POOL_BULK_PAGE_SIZE,
                          0U,
                          AP_DIAG_POOL_BULK_PAGE_COUNT,
                          AP_DIAG_DOMAIN_BULK,
                          1U,
                          USB_DIAG_V1_OBJ_CONTROL,
                          USB_DIAG_V1_FLAG_NONE,
                          0U);

    s_pools_initialized = 1U;
    if (in_isr != 0U)
    {
        taskEXIT_CRITICAL_FROM_ISR(saved_interrupt_mask);
    }
    else
    {
        taskEXIT_CRITICAL();
    }
}

ap_diag_pagebuf_t *ap_diag_pool_ap_log(void)
{
    return &s_ap_log_pagebuf;
}

ap_diag_pagebuf_t *ap_diag_pool_cps_msg(void)
{
    if (s_cps_msg_enabled == 0U)
    {
        return NULL;
    }

    return &s_cps_msg_pagebuf;
}

void ap_diag_pool_cps_msg_set_enabled(uint32_t enabled)
{
    s_cps_msg_enabled = (enabled != 0U) ? 1U : 0U;
}

uint32_t ap_diag_pool_cps_msg_enabled(void)
{
    return (s_cps_msg_enabled != 0U) ? 1U : 0U;
}

ap_diag_pagebuf_t *ap_diag_pool_bulk(void)
{
    return &s_bulk_pagebuf;
}
