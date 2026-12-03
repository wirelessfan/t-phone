/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : common.c
Description : Low-level console output and timing routines.
History:
***************************************************************************/

#include "basic_io.h"
#include "glo_timer.h"

#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* Unlocked core formatter from mini_printf. io_printf holds one lock across
 * both the timestamp prefix and the caller's message. */
extern int printf_impl(const char *fmt, va_list ap);

/*
 * Early-boot logging can run before the FreeRTOS scheduler and its primitives
 * are safe to use. Allow builds to compile out RTOS printf synchronization.
 */
#if defined(U560_IO_PRINTF_NO_RTOS_SYNC) && (U560_IO_PRINTF_NO_RTOS_SYNC == 1)
#define U560_IO_PRINTF_USE_RTOS_SYNC 0
#else
#define U560_IO_PRINTF_USE_RTOS_SYNC 1
#endif

#if U560_IO_PRINTF_USE_RTOS_SYNC
extern void rtos_printf_lock(void);
extern void rtos_printf_unlock(void);
#endif

__attribute__((weak)) int io_printf_aplog_mirror(const char *text, uint32_t len)
{
    (void)text;
    (void)len;
    return 0;
}

__attribute__((weak)) int io_printf_aplog_enabled(void)
{
    return 0;
}

__attribute__((weak)) int io_printf_aplog_uart_fallback(void)
{
    return 0;
}

static volatile uint32_t s_io_output_enabled = 1U;

void io_output_set_enabled(uint32_t enabled)
{
    s_io_output_enabled = (enabled != 0U) ? 1U : 0U;
}

uint32_t io_output_enabled(void)
{
    return s_io_output_enabled;
}

static int ts_printf(const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = printf_impl(fmt, ap);
    va_end(ap);
    return r;
}

static uint32_t u560_common_read_cntfrq(void)
{
    uint32_t value;

    __asm volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(value));
    return value;
}

static uint64_t u560_common_read_cntvct(void)
{
    uint32_t low;
    uint32_t high;

    __asm volatile("mrrc p15, 1, %0, %1, c14" : "=r"(low), "=r"(high));
    return ((uint64_t)high << 32) | low;
}

static void u560_common_elapsed_time(uint32_t *sec, uint32_t *usec_part)
{
    /*
     * Keep boot counter as two 32-bit halves to avoid LDRD/STRD, which can raise
     * an alignment fault if the linker ever places the object at a non-word-aligned
     * address (observed on early bring-up variants).
     */
    static uint32_t s_boot_cntvct_lo;
    static uint32_t s_boot_cntvct_hi;
    uint64_t now;
    uint32_t freq;
    uint64_t elapsed;
    now = u560_common_read_cntvct();
    if ((s_boot_cntvct_lo | s_boot_cntvct_hi) == 0u) {
        uint32_t lo = (uint32_t)now;
        uint32_t hi = (uint32_t)(now >> 32);
        if ((lo | hi) == 0u) {
            lo = 1u;
            hi = 0u;
        }
        s_boot_cntvct_lo = lo;
        s_boot_cntvct_hi = hi;
    }
    freq = u560_common_read_cntfrq();
    if (freq == 0u) {
        freq = 26000000u;
    }
    {
        uint64_t boot = ((uint64_t)s_boot_cntvct_hi << 32) | (uint64_t)s_boot_cntvct_lo;
        elapsed = now >= boot ? now - boot : 0U;
    }
    *sec = (uint32_t)(elapsed / freq);
    *usec_part = (uint32_t)((elapsed % freq) * 1000000U / freq);
}

static int io_printf_uart_write(const char *fmt,
                                va_list args,
                                uint32_t sec,
                                uint32_t usec_part)
{
    int ret;

#if U560_IO_PRINTF_USE_RTOS_SYNC
    rtos_printf_lock();
#endif
    ts_printf("[%5u.%06u] ", (unsigned)sec, (unsigned)usec_part);
    ret = printf_impl(fmt, args);
#if U560_IO_PRINTF_USE_RTOS_SYNC
    rtos_printf_unlock();
#endif
    return ret;
}

static int io_printf_aplog_write(const char *fmt,
                                 va_list args,
                                 uint32_t sec,
                                 uint32_t usec_part)
{
    va_list format_args;
    char buffer[384];
    int prefix_len;
    int body_len;
    int total_len;

    va_copy(format_args, args);
    prefix_len = snprintf(buffer,
                          sizeof(buffer),
                          "[%5u.%06u] ",
                          (unsigned)sec,
                          (unsigned)usec_part);
    if (prefix_len < 0)
    {
        prefix_len = 0;
    }
    else if ((size_t)prefix_len >= sizeof(buffer))
    {
        prefix_len = (int)(sizeof(buffer) - 1U);
    }

    body_len = vsnprintf(buffer + prefix_len,
                         sizeof(buffer) - (size_t)prefix_len,
                         fmt,
                         format_args);
    va_end(format_args);
    if (body_len < 0)
    {
        return 0;
    }

    total_len = prefix_len + body_len;
    if ((size_t)total_len >= sizeof(buffer))
    {
        total_len = (int)(sizeof(buffer) - 1U);
    }

    if ((total_len == 0) || (io_printf_aplog_mirror(buffer, (uint32_t)total_len) == 0))
    {
        return 0;
    }
    return body_len;
}

int rtos_vprintf(const char *fmt, va_list args)
{
    uint32_t sec;
    uint32_t usec_part;
    if (io_output_enabled() == 0U)
    {
        return 0;
    }

    u560_common_elapsed_time(&sec, &usec_part);

    if (io_printf_aplog_enabled() != 0)
    {
        int written = io_printf_aplog_write(fmt, args, sec, usec_part);
        if (io_printf_aplog_uart_fallback() == 0)
        {
            return written;
        }
    }
    return io_printf_uart_write(fmt, args, sec, usec_part);
}

int io_printf(const char *fmt, ...)
{
    va_list args;
    int ret;

    va_start(args, fmt);
    ret = rtos_vprintf(fmt, args);
    va_end(args);
    return ret;
}

void usleep(uint32_t usec)
{
    uint32_t freq;
    uint64_t start;
    uint64_t ticks;

    freq = u560_common_read_cntfrq();
    if (freq == 0u) {
        /* ARM Generic Timer (CNTVCT) runs at a fixed system-counter reference
         * clock, NOT the CPU core frequency.  26 MHz is the U560 oscillator
         * that feeds the generic timer --- same fallback used in tick.c via
         * configCPU_CLOCK_HZ.  The CPU itself runs at ~1 GHz but that is
         * irrelevant here. */
        freq = 26000000u;
    }

    ticks = ((uint64_t)freq * (uint64_t)usec) / 1000000u;
    if (ticks == 0u) {
        ticks = 1u;
    }

    start = u560_common_read_cntvct();
    while ((u560_common_read_cntvct() - start) < ticks) {
    }
}

void GTime_SetTime(GTime gtime)
{
    (void)gtime;
}

void GTime_GetTime(GTime *gtime)
{
    if (gtime != NULL) {
        *gtime = u560_common_read_cntvct();
    }
}

uint32_t GTime_getLow32(void)
{
    return (uint32_t)u560_common_read_cntvct();
}
