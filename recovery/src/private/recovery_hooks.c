/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_hooks.c
Description : FreeRTOS hooks and timer support for Recovery.
History:
***************************************************************************/

#include "FreeRTOS.h"
#include "task.h"
#include "basic_io.h"
#include "bsp_cache.h"
#include "bsp_mmu.h"
#include "bsp_gic.h"
#include "bsp_uart.h"

#include <stdint.h>
#include <string.h>

extern void FreeRTOS_Tick_Handler(void);
extern volatile uint32_t ulPortYieldRequired;

#define GTIMER_VIRTUAL_PPI_ID 27U
#define TICK_INT_PRIORITY     0xF0U

static uint32_t s_tick_counts;
static uint32_t s_boot_counter;

static uint32_t read_cntfrq(void)
{
    uint32_t v;
    __asm volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(v));
    return v;
}

static uint32_t read_cntvct32(void)
{
    uint32_t lo;
    uint32_t hi;
    (void)hi;
    __asm volatile("mrrc p15, 1, %0, %1, c14" : "=r"(lo), "=r"(hi));
    return lo;
}

static void write_cntv_tval(uint32_t v)
{
    __asm volatile("mcr p15, 0, %0, c14, c3, 0" : : "r"(v) : "memory");
}

static void write_cntv_ctl(uint32_t v)
{
    __asm volatile("mcr p15, 0, %0, c14, c3, 1" : : "r"(v) : "memory");
}

void vConfigureTickInterrupt(void)
{
    uint32_t freq = read_cntfrq();

    if (freq == 0U) {
        freq = configCPU_CLOCK_HZ;
    }
    s_tick_counts = freq / configTICK_RATE_HZ;
    if (s_tick_counts == 0U) {
        s_tick_counts = 1U;
    }

    bsp_gic_register_handler(GTIMER_VIRTUAL_PPI_ID, FreeRTOS_Tick_Handler);
    bsp_gic_set_priority_trigger(GTIMER_VIRTUAL_PPI_ID, TICK_INT_PRIORITY, 0U);
    bsp_gic_enable(GTIMER_VIRTUAL_PPI_ID);
    write_cntv_ctl(0U);
    write_cntv_tval(s_tick_counts);
    write_cntv_ctl(1U);
    __asm volatile("isb");
}

void vClearTickInterrupt(void)
{
    write_cntv_tval(s_tick_counts);
    __asm volatile("isb");
}

void vApplicationIRQHandler(uint32_t ulICCIAR)
{
    uint32_t int_id = ulICCIAR & 0x3FFU;
    bsp_isr_t isr;

    if (int_id == 1023U) {
        return;
    }

    __asm volatile("cpsie i" : : : "memory");
    isr = bsp_gic_get_handler(int_id);
    if (isr != 0) {
        isr();
    }
    (void)ulPortYieldRequired;
}

void SystemInit(void)
{
    bsp_cache_disable();
    bsp_mmu_disable();
    bsp_mmu_invalidate_tlb();
    bsp_mmu_invalidate_branch_predictor();
    bsp_mmu_init();
    bsp_mmu_enable();
    bsp_cache_enable();
    s_boot_counter = read_cntvct32();
}

void vAssertCalled(const char *pcFile, unsigned long ulLine)
{
    io_printf("recovery assert: %s:%lu\r\n", pcFile, ulLine);
    taskDISABLE_INTERRUPTS();
    for (;;) {
        __asm volatile("wfi");
    }
}

void vApplicationMallocFailedHook(void)
{
    vAssertCalled("malloc", 0);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    io_printf("recovery stack overflow: %s\r\n", name);
    vAssertCalled("stack", 0);
}

void u560_exception_entry(const void *frame)
{
    (void)frame;
    io_printf("recovery exception\r\n");
    taskDISABLE_INTERRUPTS();
    for (;;) {
        __asm volatile("wfi");
    }
}

void rtos_putchar(int ch)
{
    bsp_uart_putc(ch);
}

uint32_t u560_runtime_counter_get32(void)
{
    return read_cntvct32() - s_boot_counter;
}
