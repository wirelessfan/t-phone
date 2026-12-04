/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : mem_share.h
Description : Shared memory layout and accessors for U560 cores.
History:
***************************************************************************/

/* mem_share.h - AP view of CA7/CM3/CR8 shared memory control */
#ifndef _MEM_SHARE_H_
#define _MEM_SHARE_H_

#include <stddef.h>
#include <stdint.h>
#if !defined(U560_MEM_SHARE_NO_SLEEP_FLAGS)
#include "u560_sleep_flags.h"
#endif

/* Keep this header layout in sync with CP public/common header. */

#define C_PS_STRUP_FLASH_USE_DONE 2 /* flash is no longer held by CP */
#define C_PS_STRUP_NVM_INIT_DONE  3 /* NV items have been loaded by CP */
#define CHIP_AP_USB_DISABLED      0
#define CHIP_AP_USB_ENABLED       1
#define CHIP_AP_USB_LOG_OPEN      2

/*
 * aux_vec is a fixed three-word CP/AP ABI area.  Do not repurpose an index
 * without simultaneously changing every CP producer and AP consumer.
 *
 * [0] USB ownership (CP: 0..1, AP: >=2).
 * [1] CP->AP trace-doorbell notification counter.
 * [2] CP->AP assert-dump-doorbell notification counter.
 *
 * CP publishes the existing SLEEP_FLAGS_BASE_ADDR through extent_vec[0].
 */
#define CHIP_USB_OWNER_AUX_INDEX             0u
#define CHIP_CP2AP_TRACE_NOTIFY_CNT_AUX_INDEX 1u
#define CHIP_CP2AP_DUMP_NOTIFY_CNT_AUX_INDEX  2u

#if !defined(U560_MEM_SHARE_NO_SLEEP_FLAGS)
#define CHIP_EXTENT_SLEEP_FLAGS_BASE_INDEX 0u
#endif
#define CHIP_EXTENT_CP_RRC_STATE_INDEX      1u
#define CHIP_EXTENT_APCP_WAKE_SEQ_INDEX     2u
#define CHIP_EXTENT_APCP_WAKE_PATH_INDEX    3u
#define CHIP_EXTENT_RESERVED_START_INDEX    4u
#define CHIP_EXTENT_VEC_COUNT               4u

#define VTICKWATCH_MAGIC_ID                 0x53574447u
#define VTICKWATCH_ACCEPT_INTERVAL_TICKS    (32768u * 20u)
#define VTICKWATCH_SHARED_ADDR              0x60205160u

#define CHIP_AP_SILENT_RESET_KEY             0xA3B4u
#define CHIP_AP_DEEPSLEEP_EN_KEY              0xC5D6u
#define CHIP_SILENT_RESET_CAUSE_NONE         0u
#define CHIP_SILENT_RESET_CAUSE_AP_WATCHDOG  1u
#define CHIP_SILENT_RESET_CAUSE_PS_WATCHDOG  2u
#define CHIP_SILENT_RESET_CAUSE_PHY_WATCHDOG 3u

typedef struct
{
    volatile uint32_t watchDogMagicId;
    volatile uint32_t watchTickCnt;
    volatile uint32_t lastRtcCnt;
    volatile uint32_t acceptInterval;
} vTickWatch;

typedef struct
{
    vTickWatch ps;
    vTickWatch phy;
    vTickWatch ap;
    vTickWatch m3;
} vTickWatchShare;

#if !defined(U560_MEM_SHARE_NO_SLEEP_FLAGS)
#define CHIP_SLEEP_FLAGS_CM3_STATUS_OFFSET          0x0000u
#define CHIP_SLEEP_FLAGS_PS_STATUS_OFFSET           0x0004u
#define CHIP_SLEEP_FLAGS_PHY_STATUS_OFFSET          0x0008u
#define CHIP_SLEEP_FLAGS_A7_STATUS_OFFSET           0x000cu
#define CHIP_SLEEP_FLAGS_PS_DEEP_SLEEP_COUNT_OFFSET 0x0018u
#define CHIP_SLEEP_FLAGS_PHY_DEEP_SLEEP_COUNT_OFFSET 0x001cu

#define CHIP_CORE_STATUS_PS_PRE_SLEEP  0x0001u
#define CHIP_CORE_STATUS_PS_WHILE_WFI  0x0002u
#define CHIP_CORE_STATUS_PS_RESET_ON   0x0004u
#define CHIP_CORE_STATUS_PS_READY      0x0008u

#define CHIP_CORE_STATUS_PHY_PRE_SLEEP     0x0001u
#define CHIP_CORE_STATUS_PHY_WHILE_WFI     0x0002u
#define CHIP_CORE_STATUS_PHY_RESET_ON      0x0004u
#define CHIP_CORE_STATUS_PHY_BBSTC_RECOVER 0x0008u

/* CP owns gSleepFlags in this shared RAM window.  Validate the address
 * published through extent_vec[0] before AP dereferences it, so an older CP
 * image without extent_vec cannot turn a CP-private word into an AP pointer. */
#define CHIP_SLEEP_FLAGS_SHARED_ADDR_MIN    0x60220000u
#define CHIP_SLEEP_FLAGS_SHARED_ADDR_END    0x60240000u
#endif

typedef struct
{
    uint32_t modu_enable_magic;
    uint32_t SOC_MODU_OFF;
    uint32_t CPSS_MODU_OFF;
    uint32_t PER1_MODU_OFF;
    uint32_t PER2_MODU_OFF;
    uint32_t LED_OFF;
} modul_en_t;

/*
 * Keep the AP view the same size as the current 32-bit CP ABI.  CP-only
 * members remain opaque here, but sizeof() is consumed when locating the
 * trace-share area immediately following this structure.
 */
#define CHIP_COMMON_MEM_SHARE_CP_PRIVATE_SIZE 0x60u

#define CHIP_PS_LOG_FILTER_COUNT              4u
#define CHIP_LOG_FILTER_HIGH_LEVEL            0x07u
#define CHIP_LOG_FILTER_MIDDLE_LEVEL          0x1fu
#define CHIP_LOG_FILTER_LOW_LEVEL             0x7fu
#define CHIP_PHY_LOG_FILTER_DISABLE           0x00u
#define CHIP_PHY_LOG_FILTER_ENABLE            0x3fu

typedef struct _CHIP_COMMON_MEM_SHARE_CTL
{
    unsigned int magic_version; /* 0x5a5b5c01 */
    int cm3_startup_status;
    int ps_startup_status;
    modul_en_t modul_en;
    int16_t ap_start;
    int16_t ap_useusb;
    int16_t ps_level_gate[CHIP_PS_LOG_FILTER_COUNT]; /* L2, RRC, NAS, platform */
    int16_t phy_level_gate; /* 0x3f: enable log, 0x00: disable log */
    int aux_vec[3]; /* Indexed by CHIP_*_AUX_INDEX; see ABI contract above. */
    int16_t poweron_type;
    int16_t ap_state;
    uint32_t ap_count;
    uint16_t ap_silent_reset_key;
    uint16_t silent_reset_cause;
    /* A7 publishes this key after boot to allow CP PS/PHY deep sleep. */
    uint16_t ap_deepsleep_en_key;
    uint8_t ucFtmode;
    uint8_t rsv;
    /* [0] CP-published sleep flags base; [1] CP RRC state; [2] wake sequence;
     * [3] wake path. Keep the vector at 4 words so CPLOG trace share
     * remains aligned at 0x6021c0c0 for AP/CP tooling. */
    int32_t extent_vec[CHIP_EXTENT_VEC_COUNT];
    uint8_t cp_private[CHIP_COMMON_MEM_SHARE_CP_PRIVATE_SIZE];
} chip_common_mem_share_ctl_t;

typedef char mem_share_size_must_be_0xc0[(sizeof(chip_common_mem_share_ctl_t) == 0xc0) ? 1 : -1];
typedef char mem_share_ap_start_offset_must_be_0x24[(offsetof(chip_common_mem_share_ctl_t, ap_start) == 0x24) ? 1 : -1];
typedef char mem_share_ap_useusb_offset_must_be_0x26[(offsetof(chip_common_mem_share_ctl_t, ap_useusb) == 0x26) ? 1 : -1];
typedef char mem_share_ps_gate_offset_must_be_0x28[(offsetof(chip_common_mem_share_ctl_t, ps_level_gate) == 0x28) ? 1 : -1];
typedef char mem_share_phy_gate_offset_must_be_0x30[(offsetof(chip_common_mem_share_ctl_t, phy_level_gate) == 0x30) ? 1 : -1];
typedef char mem_share_aux2_offset_must_be_0x3c[(offsetof(chip_common_mem_share_ctl_t, aux_vec[2]) == 0x3c) ? 1 : -1];
typedef char mem_share_poweron_type_offset_must_be_0x40[(offsetof(chip_common_mem_share_ctl_t, poweron_type) == 0x40) ? 1 : -1];
typedef char mem_share_ap_count_offset_must_be_0x44[(offsetof(chip_common_mem_share_ctl_t, ap_count) == 0x44) ? 1 : -1];
typedef char mem_share_ap_silent_reset_key_offset_must_be_0x48[(offsetof(chip_common_mem_share_ctl_t, ap_silent_reset_key) == 0x48) ? 1 : -1];
typedef char mem_share_silent_reset_cause_offset_must_be_0x4a[(offsetof(chip_common_mem_share_ctl_t, silent_reset_cause) == 0x4a) ? 1 : -1];
typedef char mem_share_ap_deepsleep_en_key_offset_must_be_0x4c[(offsetof(chip_common_mem_share_ctl_t, ap_deepsleep_en_key) == 0x4c) ? 1 : -1];
typedef char mem_share_rsv_offset_must_be_0x4f[(offsetof(chip_common_mem_share_ctl_t, rsv) == 0x4f) ? 1 : -1];
typedef char mem_share_extent_vec_offset_must_be_0x50[(offsetof(chip_common_mem_share_ctl_t, extent_vec) == 0x50) ? 1 : -1];

static inline chip_common_mem_share_ctl_t *getChipCommonMemShrCtrl(void)
{
    return (chip_common_mem_share_ctl_t *)(uintptr_t)0x6021c000u;
}

#if !defined(U560_MEM_SHARE_NO_SLEEP_FLAGS)
static inline volatile uint32_t *chip_get_sleep_flags_base(
    const chip_common_mem_share_ctl_t *chipMemShrCtrPtr)
{
    uintptr_t base;

    if (chipMemShrCtrPtr == (const chip_common_mem_share_ctl_t *)0)
    {
        return (volatile uint32_t *)0;
    }

    base = (uintptr_t)(uint32_t)chipMemShrCtrPtr->extent_vec[CHIP_EXTENT_SLEEP_FLAGS_BASE_INDEX];
    if ((base < CHIP_SLEEP_FLAGS_SHARED_ADDR_MIN) ||
        (base >= CHIP_SLEEP_FLAGS_SHARED_ADDR_END) ||
        ((base & (sizeof(uint32_t) - 1u)) != 0u))
    {
        return (volatile uint32_t *)0;
    }

    return (volatile uint32_t *)base;
}
#endif

static inline volatile vTickWatchShare *chip_get_vtickwatch_share(void)
{
    return (volatile vTickWatchShare *)(uintptr_t)VTICKWATCH_SHARED_ADDR;
}

static inline int chip_is_ap_usb_owner(const chip_common_mem_share_ctl_t *chipMemShrCtrPtr)
{
    return (chipMemShrCtrPtr != (const chip_common_mem_share_ctl_t *)0) &&
           (chipMemShrCtrPtr->ap_start == 1) &&
           (chipMemShrCtrPtr->ap_useusb > 0);
}

static inline uint16_t chip_get_cplog_level_gate_mask(
    const chip_common_mem_share_ctl_t *chipMemShrCtrPtr,
    int is_phy)
{
    uint16_t gate = 0u;

    if (chipMemShrCtrPtr != (const chip_common_mem_share_ctl_t *)0)
    {
        gate = (uint16_t)((is_phy != 0) ? chipMemShrCtrPtr->phy_level_gate : chipMemShrCtrPtr->ps_level_gate[0]);
    }

    return gate;
}

static inline int chip_is_cplog_level_blocked(
    const chip_common_mem_share_ctl_t *chipMemShrCtrPtr,
    uint32_t trace_level,
    int is_phy)
{
    uint32_t level_mask = trace_level & 0xffu;
    uint16_t gate_mask = chip_get_cplog_level_gate_mask(chipMemShrCtrPtr, is_phy);

    if ((gate_mask == 0u) || (level_mask == 0u))
    {
        return 0;
    }

    while ((level_mask & 0x1u) == 0u)
    {
        level_mask >>= 1;
        gate_mask >>= 1;
    }

    return ((gate_mask & 0x1u) != 0u) ? 1 : 0;
}
#endif /* _MEM_SHARE_H_ */
