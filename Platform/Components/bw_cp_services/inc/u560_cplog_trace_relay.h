/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cplog_trace_relay.h
Description : CP log capture and trace forwarding.
History:
***************************************************************************/

#ifndef U560_CPLOG_TRACE_RELAY_H
#define U560_CPLOG_TRACE_RELAY_H

#include <stdint.h>

/* Wait in task context before an automatic CP-crash reboot. */
int u560_cplog_trace_relay_wait_assert_saved(uint32_t timeout_ms);
/* Preserve the cached identity before the monitor clears modem state. */
void u560_cplog_trace_relay_cache_assert_version(void);

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint32_t started;
    uint32_t usb_enabled;
    uint32_t usb_init_state;
    uint32_t vcp_state;
    uint32_t usb_owner;
    int32_t ap_start;
    int32_t ap_useusb;
    uint32_t cp2ap_trace_notify_cnt;
    uint32_t cp2ap_dump_notify_cnt;
    uint32_t irq_count;
    uint32_t wake_count;
    uint32_t tx_count;
    uint32_t tx_fail_count;
    uint32_t drop_count;
    int32_t last_tx_ret;
    uint32_t dump_active;
    uint32_t dump_irq_count;
    uint32_t dump_wake_count;
    uint32_t dump_run_count;
    uint32_t dump_skip_count;
    uint32_t dump_last_seq;
    uint32_t dump_request_count;
    uint32_t dump_force_pending;
    uint32_t saved_valid;
    uint32_t saved_seq;
    uint32_t saved_irq_count;
    uint32_t save_count;
    uint32_t save_fail_count;
    int32_t last_save_ret;
    uint32_t dump_notify_valid;
    uint32_t dump_notify_seq;
    uint32_t dump_notify_flags;
    uint32_t ps_req_count;
    uint32_t phy_req_count;
    uint32_t usb_done_count;
    /* CP-side shared-page health (read from trace share OCM, CP-owned). */
    uint32_t cp_ps_lost_count;
    uint32_t cp_ps_snderr_count;
    uint32_t cp_phy_lost_count;
    uint32_t cp_phy_snderr_count;
    uint32_t cp_ps_irq_count;
    uint32_t cp_phy_irq_count;
    /* Instantaneous backpressure snapshot. */
    uint32_t ps_free_pages;
    uint32_t phy_free_pages;
    uint32_t ps_qdepth;
    uint32_t phy_qdepth;
    /* Watermarks since boot (updated by the pump path). */
    uint32_t ps_qdepth_max;
    uint32_t phy_qdepth_max;
    uint32_t ps_freepages_min;
    uint32_t phy_freepages_min;
    uint32_t pending_bytes_max;
    /* Drain-side performance. */
    uint32_t tx_bytes;
    uint32_t tx_max_ms;
    uint32_t tx_slow_cnt;
    uint32_t tx_ret_closed_cnt;
    uint32_t tx_ret_busy_cnt;
    uint32_t tx_ret_eperr_cnt;
    uint32_t tx_ret_timeout_cnt;
    uint32_t tx_ret_owner_cnt;
    uint32_t starve_wake_cnt;
    uint32_t pumped_per_wake_max;
    /* Deltas since the previous get_diag call. */
    uint32_t win_ms;
    uint32_t win_tx_pages;
    uint32_t win_tx_bytes;
    uint32_t win_irq;
    uint32_t win_wake;
    uint32_t win_cp_requests;
    uint32_t win_cp_lost;
} u560_cplog_trace_relay_diag_t;

int u560_cplog_trace_relay_init(void);
void u560_cplog_trace_relay_set_ap_usb_enabled(int enabled);
void u560_cplog_trace_relay_set_ap_usb_log_open(int open);
void u560_cplog_trace_relay_set_ap_usb_log_open_from_isr(int open);
void u560_cplog_trace_relay_on_usb_disconnect(int from_isr);
int u560_cplog_trace_relay_request_dump_replay(void);
int u560_cplog_trace_relay_get_diag(u560_cplog_trace_relay_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* U560_CPLOG_TRACE_RELAY_H */
