/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_sleep_flags.h
Description : Shared sleep coordination flags.
History:
***************************************************************************/

/*
 * U560 TOPRAM sleep hand-off/debug ABI.
 *
 * This is a wire-format header: every member is a little-endian 32-bit word
 * and its offset is part of the CP/AP ABI.  Keep this file identical in the
 * CP and AP projects.  The debugger parser uses the same offsets.
 */
#ifndef U560_SLEEP_FLAGS_H
#define U560_SLEEP_FLAGS_H

#include <stddef.h>
#include <stdint.h>

#define U560_SLEEP_FLAGS_BASE_ADDR       0x6022EE40u
#define U560_SLEEP_FLAGS_SIZE            0x400u
#define U560_SLEEP_FLAGS_LAYOUT_VERSION  0x00010001u

#define U560_SLEEP_FLAGS_WORD(off)       ((uint32_t)((off) / sizeof(uint32_t)))

/* Core status bits (the PHY bit 0x8 is BBSTC recovery, not READY). */
#define U560_SLEEP_CORE_PRE_SLEEP        0x00000001u
#define U560_SLEEP_CORE_WHILE_WFI        0x00000002u
#define U560_SLEEP_CORE_RESET_ON         0x00000004u
#define U560_SLEEP_CORE_READY            0x00000008u
#define U560_SLEEP_PHY_BBSTC_RECOVER     0x00000008u

/* gR8sleepStepFlag bits. */
#define U560_SLEEP_STEP_IPI_INT          0x00000001u
#define U560_SLEEP_STEP_RING_BUF_DATA    0x00000002u
#define U560_SLEEP_STEP_RTC_WAKE_TRIG    0x00000004u
#define U560_SLEEP_STEP_CORE_AFTER_WFI   0x00000008u
#define U560_SLEEP_STEP_CORE_POWER_DOWN  0x00000010u
#define U560_SLEEP_STEP_RTC_WAKE_INT     0x00000020u
#define U560_SLEEP_STEP_CORE_IN_RESET    0x00000040u
#define U560_SLEEP_STEP_CORE_POWER_ON    0x00000080u
#define U560_SLEEP_STEP_CORE_EXIT_RESET  0x00000100u
#define U560_SLEEP_STEP_WAKE_AHEAD       0x00008000u

#define U560_SLEEP_L2C_INIT_STATE        0u
#define U560_SLEEP_L2C_DISABLE_ONGOING   1u
#define U560_SLEEP_L2C_DISABLE_DONE      2u
#define U560_SLEEP_L2C_ENABLE_READY      4u

/*
 * First abort context written by the CR8 exception vector before it enters
 * C code.  The magic word is written last, so a non-zero busy value identifies
 * a nested/interrupted capture and must never overwrite a committed record.
 */
#define U560_CR8_ABORT_RAW_MAGIC          0x43523841u /* "CR8A" */
#define U560_CR8_ABORT_RAW_BUSY           0x43523842u /* "CR8B" */
#define U560_CR8_ABORT_RAW_RECORD_SIZE    0x80u
#define U560_CR8_ABORT_RAW_PS_OFFSET      0x100u
#define U560_CR8_ABORT_RAW_PHY_OFFSET     0x180u

typedef struct u560_cr8_abort_raw_record
{
    uint32_t magic;
    uint32_t core_id;
    uint32_t exception_mode;
    uint32_t r[13];
    uint32_t lr_exception;
    uint32_t spsr;
    uint32_t cpsr;
    uint32_t lr_sys;
    uint32_t sp_sys;
    uint32_t dfsr;
    uint32_t dfar;
    uint32_t ifsr;
    uint32_t ifar;
    uint32_t reserved[7];
} u560_cr8_abort_raw_record_t;

#define U560_CR8_ABORT_RAW_RECORD_ADDR(base, core_id) \
    ((volatile u560_cr8_abort_raw_record_t *)(uintptr_t)((base) + \
     U560_CR8_ABORT_RAW_PS_OFFSET + ((core_id) * U560_CR8_ABORT_RAW_RECORD_SIZE)))

#define U560_SLEEP_FIELD_LIST(X) \
    X(0x000, core_status_cm3,       "CM3 core status") \
    X(0x004, core_status_ps,        "PS/CR8 core status") \
    X(0x008, core_status_phy,       "PHY/CR8 core status") \
    X(0x00C, core_status_a7,        "A7 core status") \
    X(0x010, ps_wakephy_semp,       "PS->PHY wake semaphore") \
    X(0x014, phy_wakeps_semp,       "PHY->PS wake semaphore") \
    X(0x018, ps_deep_sleep_count,   "PS deep-sleep count") \
    X(0x01C, phy_deep_sleep_count,  "PHY deep-sleep count") \
    X(0x020, phy_reset_step_dbg,    "PHY reset-step debug") \
    X(0x024, phy_rtc_wake_point,    "PHY RTC wake point") \
    X(0x028, phy_cm3dram_sleep_type,"PHY CM3DRAM sleep type") \
    X(0x02C, ps_phy_cpss_l2c_sync,  "PS/PHY CPSS L2C sync state") \
    X(0x030, core_sleep_in_cm3dram, "core sleep in CM3 DRAM") \
    X(0x034, phy_hpram_data_dbg4,   "PHY HPRAM debug 4") \
    X(0x038, phy_hpram_data_dbg5,   "PHY HPRAM debug 5") \
    X(0x03C, phy_hpram_data_dbg6,   "PHY HPRAM debug 6") \
    X(0x040, core_sleep_dbg,         "core sleep debug") \
    X(0x044, phy_hpram_data_dbg7,   "PHY HPRAM debug 7") \
    X(0x048, phy_hpram_data_dbg8,   "PHY HPRAM debug 8") \
    X(0x04C, phy_sysinit_wakeup_dbg,"PHY sysinit wakeup debug") \
    X(0x050, cpss_wakeup_from_sleep, "CPSS wakeup-from-sleep") \
    X(0x054, gtimer_record_hi,      "global timer record high") \
    X(0x058, gtimer_record_lo,      "global timer record low") \
    X(0x05C, rtc_record,            "RTC record") \
    X(0x060, rf_pmic_config0,       "RF PMIC config 0") \
    X(0x064, rf_pmic_config1,       "RF PMIC config 1") \
    X(0x068, rf_pmic_config2,       "RF PMIC config 2") \
    X(0x06C, rf_pmic_config3,       "RF PMIC config 3") \
    X(0x070, diag_rf_nst_test_flag, "RF NST diagnostic flag") \
    X(0x074, rf_pmic_pwrup_status,  "RF PMIC power-up status") \
    X(0x078, rf_pmic_vdd_fix_indp,  "RF PMIC VDD-FIX independent") \
    X(0x080, slp_wake_reg_cm3,      "CM3 wake register save/restore ptr") \
    X(0x084, slp_wake_reg_ps,       "PS wake register save/restore ptr") \
    X(0x088, slp_wake_reg_phy,      "PHY wake register save/restore ptr") \
    X(0x08C, slp_wake_reg_a7,       "A7 wake register save/restore ptr") \
    X(0x090, slp_l2ram_to_exram,    "L2RAM to EXRAM backup ptr") \
    X(0x0A0, slp_phy_fly_cnt,       "PHY fly-mode count") \
    X(0x0A4, slp_phy_last_phy2psmsg,"last PHY->PS message") \
    X(0x0A8, slp_phy_last_ps2phymsg,"last PS->PHY message") \
    X(0x0AC, slp_phy_hfsm,           "PHY HFSM state") \
    X(0x0B0, phy_info_irat,         "PHY cell IRAT") \
    X(0x0B4, phy_info_band,         "PHY band") \
    X(0x0B8, phy_info_cellid,       "PHY cell ID") \
    X(0x0BC, phy_info_scs,          "PHY SCS") \
    X(0x0C0, phy_dvfs_pmic_config0,  "PHY DVFS PMIC config 0") \
    X(0x0C4, phy_dvfs_pmic_config1,  "PHY DVFS PMIC config 1") \
    X(0x0C8, phy_dvfs_pmic_config2,  "PHY DVFS PMIC config 2") \
    X(0x0CC, phy_dvfs_pmic_config3,  "PHY DVFS PMIC config 3") \
    X(0x0D0, cm3_wakeup_by_pad_flag,  "CM3 wakeup by pad flag") \
    X(0x0D4, cm3_deepsleep_by_usb_flag,"CM3 deepsleep by USB flag") \
    X(0x0E0, cdrx_psslp_permit_byphy, "CDRX PS sleep permit by PHY") \
    X(0x0E4, cdrx_curr_period,        "CDRX current period (ms)") \
    X(0x0E8, cdrx_slp_rsv0,           "CDRX sleep reserved 0") \
    X(0x0EC, cdrx_slp_rsv1,           "CDRX sleep reserved 1")

typedef struct u560_sleep_flags {
#define U560_SLEEP_FIELD_STRUCT(off, name, desc) uint32_t name;
    /* 0x00..0x90 are contiguous in the deployed ABI. */
    U560_SLEEP_FIELD_STRUCT(0x000, core_status_cm3, "CM3 core status")
    U560_SLEEP_FIELD_STRUCT(0x004, core_status_ps, "PS/CR8 core status")
    U560_SLEEP_FIELD_STRUCT(0x008, core_status_phy, "PHY/CR8 core status")
    U560_SLEEP_FIELD_STRUCT(0x00C, core_status_a7, "A7 core status")
    U560_SLEEP_FIELD_STRUCT(0x010, ps_wakephy_semp, "PS->PHY wake semaphore")
    U560_SLEEP_FIELD_STRUCT(0x014, phy_wakeps_semp, "PHY->PS wake semaphore")
    U560_SLEEP_FIELD_STRUCT(0x018, ps_deep_sleep_count, "PS deep-sleep count")
    U560_SLEEP_FIELD_STRUCT(0x01C, phy_deep_sleep_count, "PHY deep-sleep count")
    U560_SLEEP_FIELD_STRUCT(0x020, phy_reset_step_dbg, "PHY reset-step debug")
    U560_SLEEP_FIELD_STRUCT(0x024, phy_rtc_wake_point, "PHY RTC wake point")
    U560_SLEEP_FIELD_STRUCT(0x028, phy_cm3dram_sleep_type, "PHY CM3DRAM sleep type")
    U560_SLEEP_FIELD_STRUCT(0x02C, ps_phy_cpss_l2c_sync, "PS/PHY CPSS L2C sync state")
    U560_SLEEP_FIELD_STRUCT(0x030, core_sleep_in_cm3dram, "core sleep in CM3 DRAM")
    U560_SLEEP_FIELD_STRUCT(0x034, phy_hpram_data_dbg4, "PHY HPRAM debug 4")
    U560_SLEEP_FIELD_STRUCT(0x038, phy_hpram_data_dbg5, "PHY HPRAM debug 5")
    U560_SLEEP_FIELD_STRUCT(0x03C, phy_hpram_data_dbg6, "PHY HPRAM debug 6")
    U560_SLEEP_FIELD_STRUCT(0x040, core_sleep_dbg, "core sleep debug")
    U560_SLEEP_FIELD_STRUCT(0x044, phy_hpram_data_dbg7, "PHY HPRAM debug 7")
    U560_SLEEP_FIELD_STRUCT(0x048, phy_hpram_data_dbg8, "PHY HPRAM debug 8")
    U560_SLEEP_FIELD_STRUCT(0x04C, phy_sysinit_wakeup_dbg, "PHY sysinit wakeup debug")
    U560_SLEEP_FIELD_STRUCT(0x050, cpss_wakeup_from_sleep, "CPSS wakeup-from-sleep")
    U560_SLEEP_FIELD_STRUCT(0x054, gtimer_record_hi, "global timer record high")
    U560_SLEEP_FIELD_STRUCT(0x058, gtimer_record_lo, "global timer record low")
    U560_SLEEP_FIELD_STRUCT(0x05C, rtc_record, "RTC record")
    U560_SLEEP_FIELD_STRUCT(0x060, rf_pmic_config0, "RF PMIC config 0")
    U560_SLEEP_FIELD_STRUCT(0x064, rf_pmic_config1, "RF PMIC config 1")
    U560_SLEEP_FIELD_STRUCT(0x068, rf_pmic_config2, "RF PMIC config 2")
    U560_SLEEP_FIELD_STRUCT(0x06C, rf_pmic_config3, "RF PMIC config 3")
    U560_SLEEP_FIELD_STRUCT(0x070, diag_rf_nst_test_flag, "RF NST diagnostic flag")
    U560_SLEEP_FIELD_STRUCT(0x074, rf_pmic_pwrup_status, "RF PMIC power-up status")
    U560_SLEEP_FIELD_STRUCT(0x078, rf_pmic_vdd_fix_indp, "RF PMIC VDD-FIX independent")
    uint32_t reserved_0x07c[1];
    U560_SLEEP_FIELD_STRUCT(0x080, slp_wake_reg_cm3, "CM3 wake register save/restore ptr")
    U560_SLEEP_FIELD_STRUCT(0x084, slp_wake_reg_ps, "PS wake register save/restore ptr")
    U560_SLEEP_FIELD_STRUCT(0x088, slp_wake_reg_phy, "PHY wake register save/restore ptr")
    U560_SLEEP_FIELD_STRUCT(0x08C, slp_wake_reg_a7, "A7 wake register save/restore ptr")
    U560_SLEEP_FIELD_STRUCT(0x090, slp_l2ram_to_exram, "L2RAM to EXRAM backup ptr")
    uint32_t reserved_0x094_to_0x09c[3];
    U560_SLEEP_FIELD_STRUCT(0x0A0, slp_phy_fly_cnt, "PHY fly-mode count")
    U560_SLEEP_FIELD_STRUCT(0x0A4, slp_phy_last_phy2psmsg, "last PHY->PS message")
    U560_SLEEP_FIELD_STRUCT(0x0A8, slp_phy_last_ps2phymsg, "last PS->PHY message")
    U560_SLEEP_FIELD_STRUCT(0x0AC, slp_phy_hfsm, "PHY HFSM state")
    U560_SLEEP_FIELD_STRUCT(0x0B0, phy_info_irat, "PHY cell IRAT")
    U560_SLEEP_FIELD_STRUCT(0x0B4, phy_info_band, "PHY band")
    U560_SLEEP_FIELD_STRUCT(0x0B8, phy_info_cellid, "PHY cell ID")
    U560_SLEEP_FIELD_STRUCT(0x0BC, phy_info_scs, "PHY SCS")
    U560_SLEEP_FIELD_STRUCT(0x0C0, phy_dvfs_pmic_config0, "PHY DVFS PMIC config 0")
    U560_SLEEP_FIELD_STRUCT(0x0C4, phy_dvfs_pmic_config1, "PHY DVFS PMIC config 1")
    U560_SLEEP_FIELD_STRUCT(0x0C8, phy_dvfs_pmic_config2, "PHY DVFS PMIC config 2")
    U560_SLEEP_FIELD_STRUCT(0x0CC, phy_dvfs_pmic_config3, "PHY DVFS PMIC config 3")
    U560_SLEEP_FIELD_STRUCT(0x0D0, cm3_wakeup_by_pad_flag, "CM3 wakeup by pad flag")
    U560_SLEEP_FIELD_STRUCT(0x0D4, cm3_deepsleep_by_usb_flag, "CM3 deepsleep by USB flag")
    uint32_t reserved_0x0d8_to_0x0dc[2];
    U560_SLEEP_FIELD_STRUCT(0x0E0, cdrx_psslp_permit_byphy, "CDRX PS sleep permit by PHY")
    U560_SLEEP_FIELD_STRUCT(0x0E4, cdrx_curr_period, "CDRX current period (ms)")
    U560_SLEEP_FIELD_STRUCT(0x0E8, cdrx_slp_rsv0, "CDRX sleep reserved 0")
    U560_SLEEP_FIELD_STRUCT(0x0EC, cdrx_slp_rsv1, "CDRX sleep reserved 1")
#undef U560_SLEEP_FIELD_STRUCT
    uint32_t reserved_0x0f0_to_0x0fc[4];
    u560_cr8_abort_raw_record_t ps_abort;
    u560_cr8_abort_raw_record_t phy_abort;
    uint32_t reserved_0x200_to_0x3fc[128];
} u560_sleep_flags_t;

#if defined(__cplusplus)
static_assert(sizeof(u560_sleep_flags_t) == U560_SLEEP_FLAGS_SIZE, "sleep flags ABI size");
static_assert(offsetof(u560_sleep_flags_t, core_status_ps) == 0x04, "sleep flags ABI offset");
static_assert(offsetof(u560_sleep_flags_t, phy_info_cellid) == 0xB8, "sleep flags ABI offset");
static_assert(sizeof(u560_cr8_abort_raw_record_t) == U560_CR8_ABORT_RAW_RECORD_SIZE, "CR8 abort ABI size");
static_assert(offsetof(u560_sleep_flags_t, ps_abort) == U560_CR8_ABORT_RAW_PS_OFFSET, "PS abort ABI offset");
static_assert(offsetof(u560_sleep_flags_t, phy_abort) == U560_CR8_ABORT_RAW_PHY_OFFSET, "PHY abort ABI offset");
#else
typedef char u560_sleep_flags_size_must_be_0x400[(sizeof(u560_sleep_flags_t) == U560_SLEEP_FLAGS_SIZE) ? 1 : -1];
typedef char u560_sleep_flags_ps_offset_must_be_0x04[(offsetof(u560_sleep_flags_t, core_status_ps) == 0x04) ? 1 : -1];
typedef char u560_sleep_flags_cellid_offset_must_be_0xb8[(offsetof(u560_sleep_flags_t, phy_info_cellid) == 0xB8) ? 1 : -1];
typedef char u560_cr8_abort_raw_size_must_be_0x80[(sizeof(u560_cr8_abort_raw_record_t) == U560_CR8_ABORT_RAW_RECORD_SIZE) ? 1 : -1];
typedef char u560_sleep_flags_ps_abort_offset_must_be_0x100[(offsetof(u560_sleep_flags_t, ps_abort) == U560_CR8_ABORT_RAW_PS_OFFSET) ? 1 : -1];
typedef char u560_sleep_flags_phy_abort_offset_must_be_0x180[(offsetof(u560_sleep_flags_t, phy_abort) == U560_CR8_ABORT_RAW_PHY_OFFSET) ? 1 : -1];
#endif

#endif /* U560_SLEEP_FLAGS_H */
