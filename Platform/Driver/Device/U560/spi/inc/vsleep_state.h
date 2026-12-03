/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : vsleep_state.h
Description : Shared sleep state layout and accessors.
History:
***************************************************************************/

/* Compact AP/CP low-power profile ABI in the reserved TopRAM window. */
#ifndef VSLEEP_STATE_H
#define VSLEEP_STATE_H

#include <stddef.h>
#include <stdint.h>

#define VSLEEP_STATE_SHARED_ADDR       0x602051A0u
#define VSLEEP_STATE_MAGIC             0x56534C50u /* "VSLP" */
#define VSLEEP_STATE_VERSION           0x00010006u
#define VSLEEP_STATE_SIZE              0x100u

#define VSLEEP_AP_PROFILE_VALID        (1u << 31)
#define VSLEEP_AP_PROFILE_LIGHT_SLEEP  (1u << 1)
#define VSLEEP_AP_PROFILE_IDLE_TASK_VALID (1u << 2)

#define VSLEEP_WRITER_CP               (1u << 0)
#define VSLEEP_WRITER_AP               (1u << 1)

typedef struct
{
    uint32_t magic;
    uint32_t version;
    uint32_t total_bytes;
    uint32_t flags;
    uint32_t boot_epoch;
    uint32_t writer_mask;
    uint32_t init_rtc32k;
    uint32_t reserved;
} vsleep_header_t;

typedef struct
{
    uint32_t seq; /* PS/RRC: even is stable, odd is being updated. */
    uint32_t rrc_state;
    uint32_t ps_state;
    uint32_t phy_state;
    uint32_t ps_dslp_wake_cnt;
    uint32_t phy_dslp_wake_cnt;
    uint32_t ps_wake_cause;
    uint32_t phy_wake_cause;
    uint32_t ps_sleep_block_mask;
    uint32_t phy_sleep_block_mask;
    uint32_t rrc_last_change_rtc32k;
    uint32_t last_cp_activity_rtc32k;
    uint32_t reserved[4];
} vsleep_cp_stats_t;

typedef struct
{
    uint32_t seq; /* AP: even is stable, odd is being updated. */
    uint32_t ap2cm3_wake_int_total;
    uint32_t ap2cm3_wake_int_when_rrc_idle;
    uint32_t ap2cm3_last_int_mask;
    uint32_t ap2cm3_last_source;
    uint32_t ap2cm3_last_rtc32k;
    uint32_t ap2cp_msg_total;
    uint32_t ap2cp_msg_when_rrc_idle;
    uint32_t ap2cp_msg_bytes_when_rrc_idle;
    uint32_t ap2cp_msg_last_id;
    uint32_t ap2cp_msg_last_rtc32k;
    uint32_t ap_profile_flags;
    uint32_t ap_profile_elapsed_rtc32k;
    /* Held the reserved word through version 0x00010006.  Reused in place so
     * the block stays 0x40 bytes and no following offset moves. */
    uint32_t ap2cm3_wakebit_total;
    uint32_t ap_light_sleep_rtc32k;
    uint32_t ap_profile_last_rtc32k;
} vsleep_ap_stats_t;

/* AP publishes this block at a low rate for JTAG consumers.  The live AP
 * stats above can change on every packet or wake event, so must not be used
 * as a one-second monitor snapshot. */
typedef struct
{
    uint32_t seq; /* AP window: even is stable, odd is being published. */
    uint32_t flags;
    uint32_t elapsed_rtc32k;
    uint32_t reserved0;
    uint32_t light_sleep_rtc32k;
    uint32_t reserved1;
    uint32_t reserved2;
    uint32_t light_sleep_pct_x100;
    uint32_t last_update_rtc32k;
    uint32_t publish_count;
    uint32_t idle_task_rtc32k;
    uint32_t idle_task_pct_x100;
    uint32_t light_sleep_of_idle_pct_x100;
    /* These use the AON RTC32K FreeRTOS runtime-counter clock.  They are
     * used to calculate Light Sleep / Idle, not to report wall-time duty. */
    uint32_t idle_task_runtime_ticks;
    uint32_t light_sleep_runtime_ticks;
    uint32_t reserved;
} vsleep_ap_profile_window_t;

typedef struct
{
    vsleep_header_t header;
    vsleep_cp_stats_t cp;
    vsleep_ap_stats_t ap;
    uint32_t phy_seq; /* PHY: even is stable, odd is being updated. */
    uint32_t cp_reserved[7];
    vsleep_ap_profile_window_t ap_window;
} vsleep_state_t;

typedef char vsleep_header_size_must_be_0x20[
    (sizeof(vsleep_header_t) == 0x20u) ? 1 : -1];
typedef char vsleep_cp_stats_size_must_be_0x40[
    (sizeof(vsleep_cp_stats_t) == 0x40u) ? 1 : -1];
typedef char vsleep_ap_stats_size_must_be_0x40[
    (sizeof(vsleep_ap_stats_t) == 0x40u) ? 1 : -1];
typedef char vsleep_ap_profile_window_size_must_be_0x40[
    (sizeof(vsleep_ap_profile_window_t) == 0x40u) ? 1 : -1];
typedef char vsleep_state_size_must_be_0x100[
    (sizeof(vsleep_state_t) == VSLEEP_STATE_SIZE) ? 1 : -1];
typedef char vsleep_cp_offset_must_be_0x20[
    (offsetof(vsleep_state_t, cp) == 0x20u) ? 1 : -1];
typedef char vsleep_ap_offset_must_be_0x60[
    (offsetof(vsleep_state_t, ap) == 0x60u) ? 1 : -1];
typedef char vsleep_phy_seq_offset_must_be_0xA0[
    (offsetof(vsleep_state_t, phy_seq) == 0xA0u) ? 1 : -1];
typedef char vsleep_ap_window_offset_must_be_0xC0[
    (offsetof(vsleep_state_t, ap_window) == 0xC0u) ? 1 : -1];

static inline volatile vsleep_state_t *vsleep_state_get(void)
{
    return (volatile vsleep_state_t *)(uintptr_t)VSLEEP_STATE_SHARED_ADDR;
}

static inline int vsleep_state_header_is_valid(const volatile vsleep_state_t *state)
{
    return (state != (const volatile vsleep_state_t *)0) &&
           (state->header.magic == VSLEEP_STATE_MAGIC) &&
           (state->header.version == VSLEEP_STATE_VERSION) &&
           (state->header.total_bytes == VSLEEP_STATE_SIZE);
}

#endif /* VSLEEP_STATE_H */
