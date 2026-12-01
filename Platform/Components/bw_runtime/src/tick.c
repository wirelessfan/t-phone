#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "ap_deepsleep.h"
#include "ap_light_sleep.h"
#include "ap_sleep_ctrl.h"
#include "bsp_gic.h"
#include "core_ca.h"
#include "u560_addr.h"
#include "tick_diag.h"

/*
 * U560 device tree exposes ARMv7 generic virtual timer:
 * PPI 11 -> GIC ID 27.
 */
#define GTIMER_VIRTUAL_PPI_ID  27u

/* For configUNIQUE_INTERRUPT_PRIORITIES=32, lowest usable is 30 << 3 = 240. */
#define TICK_INT_PRIORITY      0xF0u

static volatile uint32_t ulTimerCountsForOneTick = 0u;
static uint32_t ulTicklessAttempts = 0u;
static uint32_t ulTicklessCompleteSleeps = 0u;
static uint32_t ulTicklessDeepSleeps = 0u;
static uint32_t ulTicklessAbortSleeps = 0u;
static uint32_t ulTicklessIdleAborts = 0u;
static uint32_t ulTicklessShortExpected = 0u;
static uint32_t ulTicklessElapsedTicks = 0u;
static uint32_t ulTicklessExpectedTicks = 0u;
static uint64_t ullTicklessElapsedCounts = 0u;
static uint64_t ullTicklessExpectedCounts = 0u;
static uint64_t ullTicklessWindowStartCounts = 0u;
static uint64_t ullLightSleepCounts = 0u;
static uint32_t ulLightSleepEntries = 0u;

extern void FreeRTOS_Tick_Handler(void);

static uint32_t prvTimerCountsForOneTick(void)
{
    uint32_t ulCounts = ap_arch_cntfrq_effective() / configTICK_RATE_HZ;

    return (ulCounts != 0u) ? ulCounts : 1u;
}

static inline uint64_t prvReadCNTVCT( void )
{
    uint32_t ulLow, ulHigh;

    __asm volatile( "isb" ::: "memory" );
    __asm volatile( "mrrc p15, 1, %0, %1, c14" : "=r"( ulLow ), "=r"( ulHigh ) );
    return ( ( uint64_t ) ulHigh << 32 ) | ulLow;
}

static inline uint64_t prvReadCNTV_CVAL( void )
{
    uint32_t ulLow, ulHigh;

    __asm volatile( "mrrc p15, 3, %0, %1, c14" : "=r"( ulLow ), "=r"( ulHigh ) );
    return ( ( uint64_t ) ulHigh << 32 ) | ulLow;
}

static inline void prvWriteCNTV_CVAL( uint64_t ullValue )
{
    __asm volatile( "mcrr p15, 3, %0, %1, c14" : :
                    "r"( ( uint32_t ) ullValue ), "r"( ( uint32_t ) ( ullValue >> 32 ) ) : "memory" );
}

static inline void prvWriteCNTV_CTL(uint32_t ulValue)
{
    __asm volatile("mcr p15, 0, %0, c14, c3, 1" : : "r"(ulValue) : "memory");
}

static inline uint64_t prvReadCNTPCT(void)
{
    return __get_CNTPCT();
}

static inline uint32_t prvReadCNTV_CTL(void)
{
    uint32_t ulValue;

    __asm volatile("mrc p15, 0, %0, c14, c3, 1" : "=r"(ulValue));
    return ulValue;
}

static inline void prvCpuIrqDisable(void)
{
    __asm volatile("cpsid i" : : : "memory");
    __asm volatile("dsb");
    __asm volatile("isb");
}

static inline void prvCpuIrqEnable(void)
{
    __asm volatile("cpsie i" : : : "memory");
    __asm volatile("dsb");
    __asm volatile("isb");
}

void vConfigureTickInterrupt(void)
{
    bsp_gic_register_handler(GTIMER_VIRTUAL_PPI_ID, FreeRTOS_Tick_Handler);
    bsp_gic_set_priority_trigger(GTIMER_VIRTUAL_PPI_ID, (uint8_t)TICK_INT_PRIORITY, 0u);
    bsp_gic_enable(GTIMER_VIRTUAL_PPI_ID);

    ulTimerCountsForOneTick = prvTimerCountsForOneTick();

    prvWriteCNTV_CTL(0u);
    prvWriteCNTV_CVAL( prvReadCNTVCT() + ulTimerCountsForOneTick );
    prvWriteCNTV_CTL(1u); /* Enable, unmask interrupt. */
    ullTicklessWindowStartCounts = prvReadCNTPCT();

    __asm volatile("isb");
}

void vClearTickInterrupt(void)
{
    /* Keep the expired compare as the phase anchor and adopt calibration
     * for subsequent tick periods. Overdue ticks remain pending and are
     * handled one by one. */
    ulTimerCountsForOneTick = prvTimerCountsForOneTick();
    prvWriteCNTV_CVAL( prvReadCNTV_CVAL() + ulTimerCountsForOneTick );
    __asm volatile("isb");
}

#if configUSE_TICKLESS_IDLE
void vPortSuppressTicksAndSleep(TickType_t xExpectedIdleTime)
{
    uint32_t ulMaxSuppressedTicks;
    ap_sleep_idle_mode_t eIdleMode;
    TickType_t xModifiableIdleTime;
    TickType_t xCompleteTickPeriods = 0u;
    uint64_t ullSleepStart;
    uint64_t ullSleepEnd;
    uint64_t ullElapsedCounts;
    uint64_t ullNextTick;
    uint64_t ullWakeDeadline;
    uint64_t ullNow;
    uint32_t ulReloadCounts;
    eSleepModeStatus eSleepStatus;

    if( ( ulTimerCountsForOneTick == 0u ) || ( xExpectedIdleTime == 0u ) ||
        ( ap_sleep_tickless_idle_enabled() == 0 ) )
    {
        return;
    }

    prvCpuIrqDisable();
    /* Preserve the already scheduled first tick. Subsequent boundaries use
     * the latest frequency, frozen for both wake and elapsed-tick math.
     * This also adopts idle's calibration before a long tickless sleep. */
    ulTimerCountsForOneTick = prvTimerCountsForOneTick();
    ulMaxSuppressedTicks = 0x7fffffffu / ulTimerCountsForOneTick;
    if (xExpectedIdleTime > (TickType_t)ulMaxSuppressedTicks) {
        xExpectedIdleTime = (TickType_t)ulMaxSuppressedTicks;
    }
    eSleepStatus = eTaskConfirmSleepModeStatus();
    if (eSleepStatus == eAbortSleep) {
        ulTicklessIdleAborts++;
        prvCpuIrqEnable();
        return;
    }

    ulTicklessAttempts++;
    ulTicklessExpectedTicks += (uint32_t)xExpectedIdleTime;
    ullSleepStart = prvReadCNTPCT();
    if (ullTicklessWindowStartCounts == 0u) {
        ullTicklessWindowStartCounts = ullSleepStart;
    }
    eIdleMode = ap_sleep_select_idle_mode((uint32_t)xExpectedIdleTime);
    if (eIdleMode == AP_SLEEP_IDLE_DEEP) {
        if (ap_sleep_tickless_deep_sleep((uint32_t)xExpectedIdleTime) == 0) {
            ullSleepEnd = prvReadCNTPCT();
            ullElapsedCounts = ullSleepEnd - ullSleepStart;
            ulTicklessDeepSleeps++;
            ulTicklessCompleteSleeps++;
            xCompleteTickPeriods = (TickType_t)(ullElapsedCounts / ulTimerCountsForOneTick);
            if (xCompleteTickPeriods > xExpectedIdleTime) {
                xCompleteTickPeriods = xExpectedIdleTime;
            }
            ulTicklessElapsedTicks += (uint32_t)xCompleteTickPeriods;
            ullTicklessElapsedCounts += ullElapsedCounts;
            ullTicklessExpectedCounts += ((uint64_t)ulTimerCountsForOneTick * (uint64_t)xExpectedIdleTime);
            if (xCompleteTickPeriods > 0u) {
                traceINCREASE_TICK_COUNT(xCompleteTickPeriods);
                vTaskStepTick(xCompleteTickPeriods);
            }
            prvCpuIrqEnable();
            return;
        }

        ulTicklessAbortSleeps++;
        /* Deep sleep setup can fail before any real WFI. Restart the elapsed-time
         * baseline so the fallback light/WFI path only accounts for its own idle
         * interval. */
        ullSleepStart = prvReadCNTPCT();
    }

    if (xExpectedIdleTime < configEXPECTED_IDLE_TIME_BEFORE_SLEEP) {
        ulTicklessShortExpected++;
    }

    ullNextTick = prvReadCNTV_CVAL();
    ullNow = prvReadCNTVCT();
    if( ullNow >= ullNextTick )
    {
        /* Let the pending tick run before suppressing any more ticks. */
        prvCpuIrqEnable();
        return;
    }
    ullWakeDeadline = ullNextTick +
                      ( uint64_t ) ulTimerCountsForOneTick * ( xExpectedIdleTime - 1u );
    ulReloadCounts = ( uint32_t ) ( ullWakeDeadline - ullNow );

    prvWriteCNTV_CTL(0u);
    prvWriteCNTV_CVAL( ullWakeDeadline );
    prvWriteCNTV_CTL(1u);
    __asm volatile("isb");

    xModifiableIdleTime = xExpectedIdleTime;
    configPRE_SLEEP_PROCESSING(xModifiableIdleTime);
    if (xModifiableIdleTime > 0u) {
        if (ap_sleep_light_sleep_enabled() != 0) {
            ap_light_sleep_enter((uint32_t)xModifiableIdleTime);
        } else {
            __DSB();
            __WFI();
            __ISB();
        }
    }
    configPOST_SLEEP_PROCESSING(xModifiableIdleTime);

    ullSleepEnd = prvReadCNTPCT();
    ullNow = prvReadCNTVCT();
    ullElapsedCounts = ullSleepEnd - ullSleepStart;
    ulTicklessCompleteSleeps++;
    ullTicklessElapsedCounts += ullElapsedCounts;
    ullTicklessExpectedCounts += (uint64_t)ulReloadCounts;

    if( ullNow >= ullWakeDeadline )
    {
        xCompleteTickPeriods = xExpectedIdleTime - 1u;
    }
    else
    {
        if( ullNow >= ullNextTick )
        {
            xCompleteTickPeriods = 1u +
                ( TickType_t ) ( ( ullNow - ullNextTick ) / ulTimerCountsForOneTick );
        }
        prvWriteCNTV_CVAL( ullNextTick +
                          ( uint64_t ) xCompleteTickPeriods * ulTimerCountsForOneTick );
        __asm volatile("isb");
    }

    ulTicklessElapsedTicks += (uint32_t)xCompleteTickPeriods;

    if (xCompleteTickPeriods > 0u) {
        traceINCREASE_TICK_COUNT(xCompleteTickPeriods);
        vTaskStepTick(xCompleteTickPeriods);
    }

    prvCpuIrqEnable();
}

#endif

void vApplicationIRQHandler(uint32_t ulICCIAR)
{
    uint32_t ulIntID = ulICCIAR & 0x3FFu;
    bsp_isr_t pxISR;

    if (ulIntID == 1023u)
    {
        return;
    }

    __asm volatile("cpsie i" : : : "memory");

    pxISR = bsp_gic_get_handler(ulIntID);
    if (pxISR != (bsp_isr_t)0)
    {
        pxISR();
    }

}

void u560_tick_note_light_sleep(unsigned long long counts)
{
    ullLightSleepCounts += counts;
    ulLightSleepEntries++;
}

void u560_tick_get_diag(u560_tick_diag_t *diag)
{
    uint32_t ulCounterFreq;
    uint64_t ullNow;

    if (diag == (u560_tick_diag_t *)0)
    {
        return;
    }

    ullNow = prvReadCNTPCT();
    if (ullTicklessWindowStartCounts == 0u) {
        ullTicklessWindowStartCounts = ullNow;
    }

    ulCounterFreq = ap_arch_cntfrq_effective();

    diag->gic_id = GTIMER_VIRTUAL_PPI_ID;
    diag->priority = bsp_gic_get_priority(GTIMER_VIRTUAL_PPI_ID);
    diag->counter_freq_hz = ulCounterFreq;
    diag->fallback_freq_hz = configCPU_CLOCK_HZ;
    diag->tick_rate_hz = configTICK_RATE_HZ;
    diag->reload_count = ulTimerCountsForOneTick;
    diag->control = prvReadCNTV_CTL();
    diag->configured = (ulTimerCountsForOneTick != 0u) ? 1 : 0;
    diag->tickless_runtime_enabled = ap_sleep_tickless_idle_enabled();
    diag->tickless_attempts = ulTicklessAttempts;
    diag->tickless_complete_sleeps = ulTicklessCompleteSleeps;
    diag->tickless_deep_sleeps = ulTicklessDeepSleeps;
    diag->tickless_abort_sleeps = ulTicklessAbortSleeps;
    diag->tickless_idle_aborts = ulTicklessIdleAborts;
    diag->tickless_short_expected = ulTicklessShortExpected;
    diag->tickless_elapsed_ticks = ulTicklessElapsedTicks;
    diag->tickless_expected_ticks = ulTicklessExpectedTicks;
    diag->tickless_elapsed_counts = ullTicklessElapsedCounts;
    diag->tickless_expected_counts = ullTicklessExpectedCounts;
    diag->tickless_window_counts = ullNow - ullTicklessWindowStartCounts;
    diag->light_sleep_counts = ullLightSleepCounts;
    diag->light_sleep_entries = ulLightSleepEntries;
}

void u560_tick_diag_reset(void)
{
    uint64_t ullNow = prvReadCNTPCT();

    ulTicklessAttempts = 0u;
    ulTicklessCompleteSleeps = 0u;
    ulTicklessDeepSleeps = 0u;
    ulTicklessAbortSleeps = 0u;
    ulTicklessIdleAborts = 0u;
    ulTicklessShortExpected = 0u;
    ulTicklessElapsedTicks = 0u;
    ulTicklessExpectedTicks = 0u;
    ullTicklessElapsedCounts = 0u;
    ullTicklessExpectedCounts = 0u;
    ullTicklessWindowStartCounts = ullNow;
    ullLightSleepCounts = 0u;
    ulLightSleepEntries = 0u;
}

/* The always-on RTC includes time spent in tickless sleep. */
uint32_t u560_runtime_counter_get32(void)
{
    return *(volatile const uint32_t *)(uintptr_t)U560_AON_RTC_CUR_CNT_ADDR;
}
