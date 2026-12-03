/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : log_src_filter.h
Description : Source filtering for AP diagnostic logs.
History:
***************************************************************************/

#ifndef U560_AP_DIAG_LOG_SRC_FILTER_H
#define U560_AP_DIAG_LOG_SRC_FILTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP_DIAG_LOG_SRC_MODULE_SDIO  1U
#define AP_DIAG_LOG_SRC_MODULE_USB   2U
#define AP_DIAG_LOG_SRC_MODULE_GNSS  3U
#define AP_DIAG_LOG_SRC_MODULE_ALL   0xFFFFU

#define AP_DIAG_LOG_SRC_ITEM_ALL       0xFFFFU
#define AP_DIAG_LOG_SRC_ITEM_SDIO_CMD52 1U
#define AP_DIAG_LOG_SRC_ITEM_SDIO_CMD53 2U
#define AP_DIAG_LOG_SRC_ITEM_SDIO_EXT   3U
#define AP_DIAG_LOG_SRC_ITEM_SDIO_SG    4U
#define AP_DIAG_LOG_SRC_ITEM_SDIO_ERROR 5U
#define AP_DIAG_LOG_SRC_ITEM_USB_NETBUF 1U

#define AP_DIAG_LOG_SRC_FILTER_OP_SET 1U
#define AP_DIAG_LOG_SRC_FILTER_FLAG_ENABLED (1U << 0)

typedef struct __attribute__((packed))
{
    uint16_t op;
    uint16_t module_id;
    uint16_t item_id;
    uint16_t flags;
    uint32_t value;
} ap_diag_log_src_filter_cmd_v1_t;

int ap_diag_log_src_filter_set(uint16_t module_id, uint16_t item_id, uint32_t enabled);
uint32_t ap_diag_log_src_filter_module_enabled(uint16_t module_id);
uint32_t ap_diag_log_src_filter_item_enabled(uint16_t module_id, uint16_t item_id);
int ap_diag_log_src_filter_handle_cmd_v1(const ap_diag_log_src_filter_cmd_v1_t *cmd);

uint32_t ap_diag_log_src_filter_sdio_enabled(void);
uint32_t ap_diag_log_src_filter_sdio_mask(void);
uint32_t ap_diag_log_src_filter_sdio_event_enabled(uint16_t event_id, uint16_t flags);

uint32_t ap_diag_log_src_filter_usb_enabled(void);
uint32_t ap_diag_log_src_filter_usb_netbuf_enabled(void);
uint32_t ap_diag_log_src_filter_gnss_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* U560_AP_DIAG_LOG_SRC_FILTER_H */
