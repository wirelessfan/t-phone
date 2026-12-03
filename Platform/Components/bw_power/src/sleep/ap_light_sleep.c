/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_light_sleep.c
Description : AP light sleep control.
History:
***************************************************************************/

#include "ap_light_sleep.h"
#include "basic_io.h"
#include "core_ca.h"
#include "FreeRTOS.h"
#include "ap2syscore_comm.h"
#include "ap_sleep_internal.h"
#include "ap_sleep_ctrl.h"
#include "tick_diag.h"
#include "u560_vsleep_profile.h"
#include "u560_addr.h"

#define AP_LPC_CTRL0                 (0x6011C034u)
#define AP_LPC_CTRL1                 (0x6011C074u)

/* AP_SS_BUS_CFG (0x034): enable LPC for each AP matrix port. */
#define AP_LPC_BUS_M0_LP_EN          (1u << 1)
#define AP_LPC_BUS_M1_LP_EN          (1u << 5)
#define AP_LPC_BUS_S0_LP_EN          (1u << 9)
#define AP_LPC_BUS_S1_LP_EN          (1u << 13)
#define AP_LPC_BUS_MAIN_LP_EN        (1u << 17)
#define AP_LPC_BUS_CFG_VALUE         (AP_LPC_BUS_M0_LP_EN | \
                                      AP_LPC_BUS_M1_LP_EN | \
                                      AP_LPC_BUS_S0_LP_EN | \
                                      AP_LPC_BUS_S1_LP_EN | \
                                      AP_LPC_BUS_MAIN_LP_EN)

/* APSS_NIC_S2_CLK_LPC_CTRL (0x074): LP enable plus the ASIC LP limit. */
#define AP_LPC_NIC_S2_LP_EN          (1u << 0)
#define AP_LPC_NIC_S2_LP_LIMIT_SHIFT (8u)
#define AP_LPC_NIC_S2_LP_LIMIT       (0x7Fu << AP_LPC_NIC_S2_LP_LIMIT_SHIFT)
#define AP_LPC_NIC_S2_CFG_VALUE      (AP_LPC_NIC_S2_LP_EN | AP_LPC_NIC_S2_LP_LIMIT)

/* Only the CA7 core clock is re-armed around each WFI.  cpu2ddr and dbgatb
 * carry no state a wake path needs back, so ap_light_sleep_init() arms them
 * once and they are never saved or restored again (u560_ca7_mini-aligned). */
#define AP_CLOCK_CPU2DDR_CTRL       (0x601041F0u)
#define AP_CLOCK_CPU2DDR_STATUS     (0x601041F4u)
#define AP_CLOCK_CPUCORE_CTRL       (0x60104218u)
#define AP_CLOCK_CPUCORE_STATUS     (0x6010421Cu)
#define AP_CLOCK_DBGATB_CTRL        (0x60104220u)
#define AP_CLOCK_DBGATB_STATUS      (0x60104224u)

#define AP_CLOCK_STATUS_READY_MASK   (0x0000FF00u)
#define AP_CLOCK_STATUS_READY_VALUE   (0x00000100u)
#define AP_CLOCK_STATUS_POLL_LIMIT    64u
#define AP_RTC_COMPANION_LEAD_TICKS   (16u)

/* bsp_mmu maps 0x60000000..0x601FFFFF as Device memory.  Keep every
 * light-sleep register inside that pre-RTT peripheral section so enabling
 * MMU cannot turn a clock-gate access into a translation abort. */
#define AP_LIGHT_SLEEP_MMIO_END       (U560_PERIPH_BASE + (2u * 1024u * 1024u))
#define AP_LIGHT_SLEEP_ASSERT_MMIO(addr) \
    _Static_assert(((addr) >= U560_PERIPH_BASE) && \
                   (((addr) + sizeof(uint32_t)) <= AP_LIGHT_SLEEP_MMIO_END), \
                   "light-sleep register is outside the MMU peripheral mapping")

AP_LIGHT_SLEEP_ASSERT_MMIO(AP_LPC_CTRL0);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_LPC_CTRL1);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_CLOCK_CPU2DDR_CTRL);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_CLOCK_CPU2DDR_STATUS);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_CLOCK_CPUCORE_CTRL);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_CLOCK_CPUCORE_STATUS);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_CLOCK_DBGATB_CTRL);
AP_LIGHT_SLEEP_ASSERT_MMIO(AP_CLOCK_DBGATB_STATUS);

typedef struct
{
    uint32_t control;
    uint32_t status;
    uint32_t saved;
} ap_light_sleep_clock_t;

/* AP-local clocks can be lowered whenever the A7 enters WFI.  cpu2ddr and
 * dbgatb are armed once at init, so the per-sleep switch covers cpucore
 * only: two register save/restore pairs per idle entry are gone. */
static ap_light_sleep_clock_t s_light_sleep_level1_clocks[] =
{
    { AP_CLOCK_CPUCORE_CTRL, AP_CLOCK_CPUCORE_STATUS, 0u }, /* cpucore */
};

static uint32_t s_light_sleep_level1_clock_count =
    (uint32_t)(sizeof(s_light_sleep_level1_clocks) / sizeof(s_light_sleep_level1_clocks[0]));
/* Local A7 clocks are enabled by default. The build option gates both
 * boot-time register writes and per-WFI clock switching. */
#ifndef ENABLE_U560_LIGHT_SLEEP_CLOCK_GATING
#define ENABLE_U560_LIGHT_SLEEP_CLOCK_GATING 1
#endif
static volatile uint32_t s_static_config_bypass =
    (ENABLE_U560_LIGHT_SLEEP_CLOCK_GATING != 0) ? 0u : 1u;
static uint32_t s_static_configured;

typedef struct
{
    volatile uint32_t active;
    uint32_t seq;
    uint32_t wire_seq;
    uint32_t requests;
    uint32_t failures;
    uint32_t last_cm3_rtc;
    uint32_t last_local_rtc;
} ap_light_sleep_companion_t;

static ap_light_sleep_companion_t s_companion;

/* Keep CM3 messaging opt-in until AP/CM3 integration is complete. */
#ifndef ENABLE_U560_LIGHT_SLEEP_CM3
#define ENABLE_U560_LIGHT_SLEEP_CM3 0
#endif
static volatile uint32_t s_cm3_enabled = ENABLE_U560_LIGHT_SLEEP_CM3;

int ap_light_sleep_cm3_enabled(void)
{
    return (s_cm3_enabled != 0u) ? 1 : 0;
}

void ap_light_sleep_set_cm3_enabled(uint32_t enabled)
{
    s_cm3_enabled = (enabled != 0u) ? 1u : 0u;
}

static uint32_t ap_light_sleep_ticks_to_ms(uint32_t expected_idle_ticks)
{
    uint64_t ms;

    ms = ((uint64_t)expected_idle_ticks * 1000u +
          (uint64_t)configTICK_RATE_HZ - 1u) / (uint64_t)configTICK_RATE_HZ;
    if (ms == 0u) {
        ms = 1u;
    }
    if (ms > 0xffffffffu) {
        ms = 0xffffffffu;
    }
    return (uint32_t)ms;
}

void ap_light_sleep_init(void)
{
    if ((s_static_config_bypass != 0u) || (s_static_configured != 0u)) {
        return;
    }

    /* Match mini's four static writes. Leave AP_SS_CFG (0x6011C030) and
     * AP clock force control (0x60104610) untouched. AP_SS_CFG also holds
     * cpu_timer_en (bit 1) and cpu_ts_en (bit 0): a whole-word DMA-only
     * write of 0x10 clears both and stops CNTPCT/CNTVCT. */
    io_out32(AP_LPC_CTRL0, AP_LPC_BUS_CFG_VALUE);
    io_out32(AP_LPC_CTRL1, AP_LPC_NIC_S2_CFG_VALUE);
    io_out32(AP_CLOCK_CPU2DDR_CTRL, 0u);
    io_out32(AP_CLOCK_DBGATB_CTRL, 0u);
    __DSB();
    __ISB();
    s_static_configured = 1u;
}

static int ap_light_sleep_companion_begin(uint32_t local_target_rtc,
                                          uint32_t companion_target_rtc,
                                          uint32_t expected_sleep_ms)
{
    int request_rc;

    s_companion.seq++;
    s_companion.wire_seq = BW_M3A7_SLEEP_SEQ_PACK(BW_M3A7_SLEEP_SUBCMD_LIGHT,
                                                  s_companion.seq);
    s_companion.requests++;
    s_companion.last_cm3_rtc = companion_target_rtc;
    s_companion.last_local_rtc = local_target_rtc;
    s_companion.active = 1u;

    request_rc = ap_sleep_request_cm3_sleep(companion_target_rtc,
                                            s_companion.wire_seq,
                                            expected_sleep_ms);
    if (request_rc != 0) {
        s_companion.failures++;
        s_companion.active = 0u;
        return request_rc;
    }
    return 0;
}

static void ap_light_sleep_companion_end(void)
{
    s_companion.active = 0u;
}

static int ap_light_sleep_switch_clocks(ap_light_sleep_clock_t *clocks,
                                        uint32_t clock_count)
{
    uint32_t i;
    uint32_t status;
    uint32_t tries;

    for (i = 0u; i < clock_count; ++i) {
        clocks[i].saved = io_in32(clocks[i].control);
    }

    for (i = 0u; i < clock_count; ++i) {
        io_out32(clocks[i].control, 0u);
        __DSB();

        /* Clock switching crosses clock domains; DSB completes the write,
         * but the first status read can still describe the old clock. */
        for (tries = 0u; tries < AP_CLOCK_STATUS_POLL_LIMIT; ++tries) {
            status = io_in32(clocks[i].status);
            if ((status & AP_CLOCK_STATUS_READY_MASK) == AP_CLOCK_STATUS_READY_VALUE) {
                break;
            }
        }
        if ((status & AP_CLOCK_STATUS_READY_MASK) !=
            AP_CLOCK_STATUS_READY_VALUE) {
            return -1;
        }
    }

    __DSB();
    __ISB();
    return 0;
}

static void ap_light_sleep_restore_clocks(ap_light_sleep_clock_t *clocks,
                                          uint32_t clock_count)
{
    uint32_t i = clock_count;

    while (i > 0u) {
        --i;
        io_out32(clocks[i].control, clocks[i].saved);
        __DSB();
    }

    __ISB();
}

int ap_light_sleep_is_supported(void)
{
    return 1;
}

void ap_light_sleep_enter(uint32_t expected_idle_ticks)
{
    uint32_t begin_rtc32k;
    uint32_t end_rtc32k;
    uint32_t begin_runtime_ticks;
    uint32_t end_runtime_ticks;
    uint32_t expected_sleep_ms;
    uint32_t sleep_rtc_ticks;
    uint32_t local_target_rtc;
    uint32_t companion_target_rtc = 0u;
    uint64_t wfi_start;
    int cm3_enabled = ap_light_sleep_cm3_enabled();
    int level1_active = 0;

    /* Tickless enters with the scheduler suspended and IRQ masked. Do not
     * use io_printf here: the UART backend takes a mutex with portMAX_DELAY,
     * which asserts in this context even when the mutex is available.
     * Use the existing tick/vsleep counters for sleep diagnostics instead. */
    ap_arch_counter_calibration_before_light_sleep();
    expected_sleep_ms = ap_light_sleep_ticks_to_ms(expected_idle_ticks);
    begin_runtime_ticks = u560_runtime_counter_get32();
    begin_rtc32k = ap_rtc_current();

    /* The same build option controls init-time writes and dynamic switching. */
    if (s_static_config_bypass == 0u) {
        if (ap_light_sleep_switch_clocks(s_light_sleep_level1_clocks,
                                         s_light_sleep_level1_clock_count) != 0) {
            ap_light_sleep_restore_clocks(s_light_sleep_level1_clocks,
                                          s_light_sleep_level1_clock_count);
            return;
        }
        level1_active = 1;
    }

    sleep_rtc_ticks = ap_ms_to_rtc_ticks(expected_sleep_ms);
    local_target_rtc = begin_rtc32k + sleep_rtc_ticks;
    if (cm3_enabled != 0) {
        companion_target_rtc = (sleep_rtc_ticks > AP_RTC_COMPANION_LEAD_TICKS) ?
            (local_target_rtc - AP_RTC_COMPANION_LEAD_TICKS) : begin_rtc32k;
        (void)ap_light_sleep_companion_begin(local_target_rtc,
                                             companion_target_rtc,
                                             expected_sleep_ms);
    }

    u560_vsleep_profile_light_sleep_enter(begin_rtc32k);

    /* CA7's generic timer remains the terminal wake source. Other SYS
     * interrupts are ordinary early wake sources handled by FreeRTOS.
     * Tickless calls with IRQ masked: no task can preempt these counters.
     * Exclude setup and clock restore from WFI residency. */
    __DSB();
    wfi_start = __get_CNTPCT();
    __WFI();
    __ISB();
    u560_tick_note_light_sleep(__get_CNTPCT() - wfi_start);

    ap_light_sleep_companion_end();
    if (level1_active != 0) {
        ap_light_sleep_restore_clocks(s_light_sleep_level1_clocks,
                                      s_light_sleep_level1_clock_count);
    }
    end_rtc32k = ap_rtc_current();
    end_runtime_ticks = u560_runtime_counter_get32();
    u560_vsleep_profile_light_sleep_exit(
        begin_rtc32k,
        end_rtc32k,
        end_runtime_ticks - begin_runtime_ticks);
}
