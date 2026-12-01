#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "bsp_uart.h"
#include "mem_share.h"
#include "u560_addr.h"
#include "ap_sleep_ctrl.h"
#include "crash_diag.h"
#include "rtos_common_hooks.h"
#include "sys_monitor.h"
#if defined(ENABLE_U560_CP_STATE_MONITOR) && (ENABLE_U560_CP_STATE_MONITOR == 1)
#include "u560_cp_state_monitor.h"
#endif
#include "u560_vsleep_profile.h"

#define U560_IDLE_HOOK_MAX_CALLBACKS 4

typedef struct
{
    u560_idle_hook_fn_t fn;
    void *arg;
} u560_idle_hook_slot_t;

static SemaphoreHandle_t s_print_lock;
static u560_idle_hook_slot_t s_idle_hooks[U560_IDLE_HOOK_MAX_CALLBACKS];
static uint32_t s_malloc_fail_count;
static StackType_t s_idle_task_stack[configU560_IDLE_TASK_STACK_DEPTH_WORDS]
    __attribute__((aligned(64), section(".dma_uncached")));
extern volatile uint32_t ulPortInterruptNesting;
extern void reset(void);
extern uint32_t _etext;

void u560_ap_vtickwatch_init(void)
{
    volatile vTickWatch *watch = &chip_get_vtickwatch_share()->ap;

    /* Shared RAM may retain a valid magic across a silent reboot. */
    watch->watchDogMagicId = 0u;
    __asm volatile("dmb sy" ::: "memory");
    watch->acceptInterval = VTICKWATCH_ACCEPT_INTERVAL_TICKS;
}

static void u560_ap_vtickwatch_touch(void)
{
    volatile vTickWatch *watch = &chip_get_vtickwatch_share()->ap;

    watch->watchTickCnt++;
    watch->lastRtcCnt = *(volatile uint32_t *)(uintptr_t)U560_AON_RTC_CUR_CNT_ADDR;
}

void u560_ap_vtickwatch_enable(void)
{
    volatile vTickWatch *watch = &chip_get_vtickwatch_share()->ap;

    /* Publish a fresh timestamp before CM3 starts checking this slot. */
    u560_ap_vtickwatch_touch();
    __asm volatile("dmb sy" ::: "memory");
    watch->watchDogMagicId = VTICKWATCH_MAGIC_ID;
}

static bool rtos_printf_in_isr(void)
{
    return ulPortInterruptNesting != 0UL;
}

static bool u560_idle_hook_fn_is_valid(u560_idle_hook_fn_t fn)
{
    uintptr_t raw = (uintptr_t)fn;
    uintptr_t addr = raw & ~((uintptr_t)1u);
    uintptr_t text_start = (uintptr_t)&reset;
    uintptr_t text_end = (uintptr_t)&_etext;

    if (fn == NULL)
    {
        return false;
    }

    return (addr >= text_start) && (addr < text_end);
}

void rtos_putchar(int ch)
{
    bsp_uart_putc((unsigned char)ch);
}

void rtos_printf_lock(void)
{
    if (rtos_printf_in_isr())
    {
        return;
    }

    if (s_print_lock)
    {
        (void)xSemaphoreTake(s_print_lock, portMAX_DELAY);
    }
}

void rtos_printf_unlock(void)
{
    if (rtos_printf_in_isr())
    {
        return;
    }

    if (s_print_lock)
    {
        (void)xSemaphoreGive(s_print_lock);
    }
}

void rtos_printf_init(void)
{
    if (!s_print_lock)
    {
        s_print_lock = xSemaphoreCreateMutex();
    }

    u560_vsleep_profile_init();
}

BaseType_t u560_idle_hook_register(u560_idle_hook_fn_t fn, void *arg)
{
    size_t i;

    if (fn == NULL)
    {
        return pdFAIL;
    }

    taskENTER_CRITICAL();
    for (i = 0; i < U560_IDLE_HOOK_MAX_CALLBACKS; i++)
    {
        if (s_idle_hooks[i].fn == fn && s_idle_hooks[i].arg == arg)
        {
            taskEXIT_CRITICAL();
            return pdPASS;
        }
    }

    for (i = 0; i < U560_IDLE_HOOK_MAX_CALLBACKS; i++)
    {
        if (s_idle_hooks[i].fn == NULL)
        {
            s_idle_hooks[i].fn = fn;
            s_idle_hooks[i].arg = arg;
            taskEXIT_CRITICAL();
            return pdPASS;
        }
    }
    taskEXIT_CRITICAL();

    return pdFAIL;
}

BaseType_t u560_idle_hook_unregister(u560_idle_hook_fn_t fn, void *arg)
{
    size_t i;

    if (fn == NULL)
    {
        return pdFAIL;
    }

    taskENTER_CRITICAL();
    for (i = 0; i < U560_IDLE_HOOK_MAX_CALLBACKS; i++)
    {
        if (s_idle_hooks[i].fn == fn && s_idle_hooks[i].arg == arg)
        {
            s_idle_hooks[i].fn = NULL;
            s_idle_hooks[i].arg = NULL;
            taskEXIT_CRITICAL();
            return pdPASS;
        }
    }
    taskEXIT_CRITICAL();

    return pdFAIL;
}

void u560_idle_hook_sanitize(void)
{
    size_t i;

    taskENTER_CRITICAL();
    for (i = 0; i < U560_IDLE_HOOK_MAX_CALLBACKS; i++)
    {
        if (!u560_idle_hook_fn_is_valid(s_idle_hooks[i].fn))
        {
            s_idle_hooks[i].fn = NULL;
            s_idle_hooks[i].arg = NULL;
        }
    }
    taskEXIT_CRITICAL();
}

void vApplicationIdleHook(void)
{
    size_t i;

    /* Idle hook is the shared low-priority maintenance point.
     * Callbacks must be quick and must never block. */
    for (i = 0; i < U560_IDLE_HOOK_MAX_CALLBACKS; i++)
    {
        u560_idle_hook_fn_t fn = s_idle_hooks[i].fn;
        void *arg = s_idle_hooks[i].arg;

        if (!u560_idle_hook_fn_is_valid(fn))
        {
            if (fn != NULL)
            {
                char msg[96];
                int len = snprintf(msg,
                                   sizeof(msg),
                                   "idle hook: drop invalid callback=0x%08lx slot=%lu\r\n",
                                   (unsigned long)((uintptr_t)fn),
                                   (unsigned long)i);

                s_idle_hooks[i].fn = NULL;
                s_idle_hooks[i].arg = NULL;
                if (len > 0)
                {
                    bsp_uart_write_raw(msg, len);
                }
            }
            continue;
        }

        if (fn != NULL)
        {
            fn(arg);
        }
    }

    /* Idle hook stays as the shared maintenance point. Final low-power handoff
     * is owned by the tickless path so light/deep decisions stay in one place. */
    u560_ap_vtickwatch_touch();
    sys_monitor_idle_hook();
#if defined(ENABLE_U560_CP_STATE_MONITOR) && (ENABLE_U560_CP_STATE_MONITOR == 1)
    u560_cp_state_monitor_idle_hook();
#endif
    u560_vsleep_profile_idle_tick();
#if ENABLE_U560_SLEEP
    ap_sleep_idle_maintenance();
#endif
}

void vApplicationMallocFailedHook(void)
{
    char msg[128];
    uint32_t fail_count;

    taskENTER_CRITICAL();
    fail_count = ++s_malloc_fail_count;
    taskEXIT_CRITICAL();

    /* Keep the allocation path non-blocking and avoid flooding the UART. */
    if ((fail_count & (fail_count - 1u)) == 0u)
    {
        (void)snprintf(msg,
                       sizeof(msg),
                       "rtos: malloc failed count=%lu free_heap=%lu min_ever=%lu, request dropped\r\n",
                       (unsigned long)fail_count,
                       (unsigned long)xPortGetFreeHeapSize(),
                       (unsigned long)xPortGetMinimumEverFreeHeapSize());
        bsp_uart_write_raw(msg, (int)strlen(msg));
    }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    /* Direct UART write - safe even with a corrupted heap/stack. */
    bsp_uart_write_raw("\r\n*** STACK OVERFLOW: task=", 26);
    bsp_uart_write_raw(pcTaskName, (int)strlen(pcTaskName));
    bsp_uart_write_raw(" ***\r\n", 6);
    u560_crash_assert("stack_overflow", 0u,
                      (uintptr_t)__builtin_return_address(0),
                      u560_get_caller_frame_pointer());
}

StackType_t *vApplicationGetIdleStask(void)
{
    return s_idle_task_stack;
}
