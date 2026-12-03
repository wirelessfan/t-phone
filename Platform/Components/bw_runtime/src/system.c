/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : system.c
Description : Cortex-A7 system initialization.
History:
***************************************************************************/

#include <stdint.h>

#include "core_ca.h"

#include "bsp_cache.h"
#include "bsp_mmu.h"
#include "crash_diag.h"
#include "dw_clk.h"

static __attribute__((unused)) void prvEnableFPU(void)
{
    uint32_t v;

    /*
     * NOTE:
     * VFP/NEON enable is done in early startup assembly (cstartup.s) to match
     * the U-Boot boot path and avoid any dependence on later C runtime state.
     * Keep this function as a stub for now to minimize churn.
     */
    (void)v;
}

static void prvClearFaultStatusRegisters(void)
{
    /*
     * Clear architected fault status latches during early boot so non-fault
     * crash paths such as assert()/abort() do not print stale status values
     * left behind by firmware or a previous stage.
     */
    __set_DFSR(0u);
    __set_DFAR(0);
    __set_IFSR(0u);
    __set_IFAR(0);

    /* Auxiliary fault status registers are separate latches on ARMv7-A. */
    __asm volatile("mcr p15, 0, %0, c5, c1, 0" : : "r"(0u)); /* ADFSR */
    __asm volatile("mcr p15, 0, %0, c5, c1, 1" : : "r"(0u)); /* AIFSR */
    __DSB();
    __ISB();
}

/* FreeRTOSConfig.h expects this symbol. */
void vAssertCalled(const char *pcFile, unsigned long ulLine)
{
    u560_crash_assert(pcFile,
                      ulLine,
                      (uintptr_t)__builtin_return_address(0),
                      u560_get_caller_frame_pointer());
}

/* Startup calls this before main(). */
void SystemInit(void)
{
    /*
     * Startup has already disabled MMU/cache in SCTLR. Re-assert a clean
     * maintenance sequence before installing page tables.
     */
#if defined(U560_DISABLE_DCACHE) && (U560_DISABLE_DCACHE == 1)
    /*
     * HyperRAM bring-up: avoid any D-cache clean/writeback operations during early
     * boot. Startup already cleared SCTLR.C, so don't call bsp_cache_disable()
     * here (it would clean+invalidate and may write back).
     */
    bsp_icache_disable();
    bsp_branch_predictor_disable();
#else
    bsp_cache_disable();
#endif
    bsp_mmu_disable();

    __set_TLBIALL(0u);
    bsp_mmu_invalidate_branch_predictor();
    __set_ICIALLU(0u);
    __DSB();
    __ISB();

    prvClearFaultStatusRegisters();

    /* Match the AP counter's 26 MHz timebase before any timer users start. */
    dw_clk_set(TIMER_AP_CLK_CTRL, AP_TIMER_CLK_26M, CLK_NO_DIV);
    __DSB();
    __ISB();

    bsp_mmu_init();
    bsp_mmu_enable();

    /*
     * Extra safety for early-boot hangs: invalidate (and for D$, clean+invalidate)
     * cache state once the final page tables are installed, before enabling caches.
     * This helps if a previous stage left stale lines or if attributes changed.
     */
    bsp_branch_predictor_invalidate_all();
    bsp_icache_invalidate_all();

#if defined(U560_DISABLE_DCACHE) && (U560_DISABLE_DCACHE == 1)
    /* Do not clean (writeback) any D-cache lines during HyperRAM bring-up. */
    bsp_dcache_invalidate_all();
#else
    bsp_dcache_clean_invalidate_all();
#endif
    __DSB();
    __ISB();

#if defined(U560_DISABLE_DCACHE) && (U560_DISABLE_DCACHE == 1)
    /* Keep D-cache off; I-cache is still useful for stability/perf. */
    bsp_icache_enable();
    bsp_branch_predictor_enable();
    __DSB();
    __ISB();
#else
    bsp_cache_enable();
#endif
}
