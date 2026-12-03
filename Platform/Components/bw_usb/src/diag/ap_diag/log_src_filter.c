/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : log_src_filter.c
Description : Source filtering for AP diagnostic logs.
History:
***************************************************************************/

#include "ap_diag/log_src_filter.h"

#include <stddef.h>

#include "u560_sdio_trace.h"

#define AP_DIAG_LOG_SRC_MAX_MODULES 16U
#define AP_DIAG_LOG_SRC_ITEM_MASK_ALL 0xFFFFFFFFUL

typedef struct
{
    uint16_t module_id;
    uint16_t reserved;
    volatile uint32_t module_enabled;
    volatile uint32_t item_mask;
} ap_diag_log_src_filter_state_t;

/* SDIO defaults OFF (module_enabled=0, empty item_mask). USB/RNDIS netbuf
 * also off; GNSS remains on for existing capture workflows. */
static ap_diag_log_src_filter_state_t s_log_src_filters[AP_DIAG_LOG_SRC_MAX_MODULES] = {
    {AP_DIAG_LOG_SRC_MODULE_SDIO, 0U, 0U, 0U},
    {AP_DIAG_LOG_SRC_MODULE_USB, 0U, 0U, 0U},
    {AP_DIAG_LOG_SRC_MODULE_GNSS, 0U, 1U, AP_DIAG_LOG_SRC_ITEM_MASK_ALL},
};

static ap_diag_log_src_filter_state_t *log_src_find_slot(uint16_t module_id)
{
    uint32_t i;

    for (i = 0U; i < AP_DIAG_LOG_SRC_MAX_MODULES; i++)
    {
        if (s_log_src_filters[i].module_id == module_id)
        {
            return &s_log_src_filters[i];
        }
    }

    return NULL;
}

static ap_diag_log_src_filter_state_t *log_src_alloc_slot(uint16_t module_id)
{
    uint32_t i;

    for (i = 0U; i < AP_DIAG_LOG_SRC_MAX_MODULES; i++)
    {
        if (s_log_src_filters[i].module_id == 0U)
        {
            s_log_src_filters[i].module_id = module_id;
            s_log_src_filters[i].module_enabled = 1U;
            s_log_src_filters[i].item_mask = AP_DIAG_LOG_SRC_ITEM_MASK_ALL;
            return &s_log_src_filters[i];
        }
    }

    return NULL;
}

static ap_diag_log_src_filter_state_t *log_src_ensure_slot(uint16_t module_id)
{
    ap_diag_log_src_filter_state_t *slot = log_src_find_slot(module_id);

    if (slot != NULL)
    {
        return slot;
    }

    return log_src_alloc_slot(module_id);
}

static uint32_t log_src_item_bit(uint16_t item_id)
{
    if ((item_id == 0U) || (item_id > 32U))
    {
        return 0U;
    }

    return (uint32_t)(1UL << (uint32_t)(item_id - 1U));
}

static void log_src_set_slot(ap_diag_log_src_filter_state_t *slot,
                             uint16_t item_id,
                             uint32_t enabled)
{
    uint32_t bit;
    uint32_t mask;

    if (slot == NULL)
    {
        return;
    }

    enabled = (enabled != 0U) ? 1U : 0U;
    if (item_id == AP_DIAG_LOG_SRC_ITEM_ALL)
    {
        slot->module_enabled = enabled;
        slot->item_mask = enabled ? AP_DIAG_LOG_SRC_ITEM_MASK_ALL : 0U;
        return;
    }

    bit = log_src_item_bit(item_id);
    if (bit == 0U)
    {
        return;
    }

    mask = slot->item_mask;
    if (enabled != 0U)
    {
        mask |= bit;
        slot->module_enabled = 1U;
    }
    else
    {
        mask &= ~bit;
    }
    slot->item_mask = mask;
}

int ap_diag_log_src_filter_set(uint16_t module_id, uint16_t item_id, uint32_t enabled)
{
    ap_diag_log_src_filter_state_t *slot;
    uint32_t i;

    if (module_id == AP_DIAG_LOG_SRC_MODULE_ALL)
    {
        for (i = 0U; i < AP_DIAG_LOG_SRC_MAX_MODULES; i++)
        {
            if (s_log_src_filters[i].module_id != 0U)
            {
                log_src_set_slot(&s_log_src_filters[i], item_id, enabled);
            }
        }
        return 0;
    }

    slot = log_src_ensure_slot(module_id);
    if (slot == NULL)
    {
        return -1;
    }

    log_src_set_slot(slot, item_id, enabled);
    return 0;
}

uint32_t ap_diag_log_src_filter_module_enabled(uint16_t module_id)
{
    ap_diag_log_src_filter_state_t *slot;

    if (module_id == AP_DIAG_LOG_SRC_MODULE_ALL)
    {
        return 1U;
    }

    slot = log_src_find_slot(module_id);
    if (slot == NULL)
    {
        return 1U;
    }

    return (slot->module_enabled != 0U) ? 1U : 0U;
}

uint32_t ap_diag_log_src_filter_item_enabled(uint16_t module_id, uint16_t item_id)
{
    ap_diag_log_src_filter_state_t *slot;
    uint32_t bit;

    if (item_id == AP_DIAG_LOG_SRC_ITEM_ALL)
    {
        return ap_diag_log_src_filter_module_enabled(module_id);
    }

    slot = log_src_find_slot(module_id);
    if (slot == NULL)
    {
        return 1U;
    }
    if (slot->module_enabled == 0U)
    {
        return 0U;
    }

    bit = log_src_item_bit(item_id);
    if (bit == 0U)
    {
        return 1U;
    }

    return ((slot->item_mask & bit) != 0U) ? 1U : 0U;
}

int ap_diag_log_src_filter_handle_cmd_v1(const ap_diag_log_src_filter_cmd_v1_t *cmd)
{
    uint32_t enabled;

    if (cmd == NULL)
    {
        return -1;
    }
    if (cmd->op != AP_DIAG_LOG_SRC_FILTER_OP_SET)
    {
        return -2;
    }

    enabled = ((cmd->flags & AP_DIAG_LOG_SRC_FILTER_FLAG_ENABLED) != 0U) ? 1U : 0U;
    return ap_diag_log_src_filter_set(cmd->module_id, cmd->item_id, enabled);
}

uint32_t ap_diag_log_src_filter_sdio_enabled(void)
{
    return ap_diag_log_src_filter_module_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO);
}

uint32_t ap_diag_log_src_filter_sdio_mask(void)
{
    ap_diag_log_src_filter_state_t *slot;

    slot = log_src_find_slot(AP_DIAG_LOG_SRC_MODULE_SDIO);
    if (slot == NULL)
    {
        return AP_DIAG_LOG_SRC_ITEM_MASK_ALL;
    }

    return slot->item_mask;
}

uint32_t ap_diag_log_src_filter_sdio_event_enabled(uint16_t event_id, uint16_t flags)
{
    uint16_t op_item = AP_DIAG_LOG_SRC_ITEM_ALL;
    uint32_t is_error = ((flags & AP_DIAG_WIFI_SDIO_FLAG_ERROR) != 0U) ? 1U : 0U;

    if (ap_diag_log_src_filter_sdio_enabled() == 0U)
    {
        return 0U;
    }

    switch (event_id)
    {
    case AP_DIAG_WIFI_SDIO_EVT_CMD52_BEGIN:
    case AP_DIAG_WIFI_SDIO_EVT_CMD52_DONE:
        op_item = AP_DIAG_LOG_SRC_ITEM_SDIO_CMD52;
        break;
    case AP_DIAG_WIFI_SDIO_EVT_CMD53_BEGIN:
    case AP_DIAG_WIFI_SDIO_EVT_CMD53_DONE:
        op_item = AP_DIAG_LOG_SRC_ITEM_SDIO_CMD53;
        break;
    case AP_DIAG_WIFI_SDIO_EVT_CMD53_CMD_FAIL:
    case AP_DIAG_WIFI_SDIO_EVT_CMD53_XFER_FAIL:
        op_item = AP_DIAG_LOG_SRC_ITEM_SDIO_CMD53;
        is_error = 1U;
        break;
    case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_BEGIN:
    case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_DONE:
        op_item = AP_DIAG_LOG_SRC_ITEM_SDIO_EXT;
        break;
    case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_BEGIN:
    case AP_DIAG_WIFI_SDIO_EVT_IO_RW_EXT_SG_DONE:
        op_item = AP_DIAG_LOG_SRC_ITEM_SDIO_SG;
        break;
    default:
        return 1U;
    }

    if (ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO, op_item) == 0U)
    {
        return 0U;
    }
    if ((is_error != 0U) &&
        (ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_SDIO,
                                            AP_DIAG_LOG_SRC_ITEM_SDIO_ERROR) == 0U))
    {
        return 0U;
    }

    return 1U;
}

uint32_t ap_diag_log_src_filter_usb_enabled(void)
{
    return ap_diag_log_src_filter_module_enabled(AP_DIAG_LOG_SRC_MODULE_USB);
}

uint32_t ap_diag_log_src_filter_usb_netbuf_enabled(void)
{
    return ap_diag_log_src_filter_item_enabled(AP_DIAG_LOG_SRC_MODULE_USB,
                                               AP_DIAG_LOG_SRC_ITEM_USB_NETBUF);
}

uint32_t ap_diag_log_src_filter_gnss_enabled(void)
{
    return ap_diag_log_src_filter_module_enabled(AP_DIAG_LOG_SRC_MODULE_GNSS);
}
