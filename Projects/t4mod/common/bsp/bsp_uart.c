/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bsp_uart.c
Description : Board UART initialization and console I/O.
History:
***************************************************************************/

#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "armv7_system.h"
#include "bsp_gic.h"
#include "basic_io.h"
#include "bsp_uart.h"
#include "dw_clk.h"

/* U560 P1 UART3 (DesignWare APB UART, 16550 register model). */
#define UART_BASE                0x62007000u

#include "board_config.h"
#define UART_BAUDRATE U560_BOARD_UART_BAUD

#define UART_CLK_CTRL            UART3_CLK_CTRL
#if (UART_BAUDRATE == 115200u)
#define UART_CLOCK_HZ            26000000u
#define UART_WCLK_SEL            UART_CLK_26M   //keep the src clk as 26Mhz to save power
#else
#define UART_CLOCK_HZ            100000000u
#define UART_WCLK_SEL            UART_CLK_100M
#endif

#define UART_THR_DLL_OFFSET      0x00u
#define UART_RBR_OFFSET          0x00u
#define UART_DLH_IER_OFFSET      0x04u
#define UART_IIR_FCR_OFFSET      0x08u
#define UART_LCR_OFFSET          0x0Cu
#define UART_MCR_OFFSET          0x10u
#define UART_LSR_OFFSET          0x14u
#define UART_DLF_OFFSET          0xC0u

#ifndef UART3_IRQn
#define UART3_IRQn               (32u + 25u)
#endif

#define UART_LCR_WLEN_8          0x03u
#define UART_LCR_DLAB            0x80u

#define UART_IER_DATA_AVAIL      0x01u
#define UART_IER_LINE_STATUS     0x04u

#define UART_IIR_NO_INT          0x01u
#define UART_IIR_INT_ID_MASK     0x0Fu
#define UART_IIR_DATA_AVAIL      0x04u
#define UART_IIR_LINE_STATUS     0x06u
#define UART_IIR_RX_TIMEOUT      0x0Cu

#define UART_FCR_FIFO_EN         0x01u
#define UART_FCR_RX_FIFO_RST     0x02u
#define UART_FCR_TX_FIFO_RST     0x04u
#define UART_FCR_RX_TRIG_1_2_FULL 0x80u

#define UART_LSR_DR              0x01u
#define UART_LSR_THRE            0x20u

static uint32_t s_uart_divisor;
static uint32_t s_uart_dlf;
static uint32_t s_uart_clock_hz = UART_CLOCK_HZ;
static int s_uart_initialized;
static bsp_uart_rx_notify_t s_uart_rx_notify;
static void *s_uart_rx_notify_arg;
static volatile uint32_t s_uart_rx_irq_count;
static volatile uint32_t s_uart_rx_notify_count;
static volatile int s_uart_rx_irq_enabled;

static inline uint32_t mmio_read(uint32_t addr)
{
    return *(volatile uint32_t *)addr;
}

static inline void mmio_write(uint32_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}

static inline void uart_putc_raw(uint8_t c)
{
    while ((mmio_read(UART_BASE + UART_LSR_OFFSET) & UART_LSR_THRE) == 0u)
    {
    }
    mmio_write(UART_BASE + UART_THR_DLL_OFFSET, (uint32_t)c);
}

static uint32_t uart_calc_divisor(uint32_t clock_hz, uint32_t baudrate)
{
    uint32_t denominator;
    uint32_t divisor;

    denominator = baudrate * 16u;
    if (denominator == 0u)
    {
        return 1u;
    }

    divisor = clock_hz / denominator;
    if (divisor == 0u)
    {
        divisor = 1u;
    }

    return divisor;
}

static uint32_t uart_calc_dlf(uint32_t clock_hz, uint32_t baudrate, uint32_t divisor)
{
    uint64_t denominator;
    uint64_t base_rate;
    uint64_t remainder;

    denominator = (uint64_t)baudrate * 16u;
    base_rate = (uint64_t)divisor * denominator;
    if ((denominator == 0u) || ((uint64_t)clock_hz <= base_rate))
    {
        return 0u;
    }

    remainder = (uint64_t)clock_hz - base_rate;

    /* Match DesignWare DLF rounding instead of truncating the fractional part. */
    return (uint32_t)((remainder * 16u + (denominator / 2u)) / denominator);
}

static void uart3_clock_init(void)
{
#if (CONFIG_CPTOP_VERSION == 0x1)
    dw_clk_set(UART_CLK_CTRL, 0u, UART_WCLK_SEL, 0u);
#else
    dw_clk_set(UART_CLK_CTRL, UART_WCLK_SEL, 0u);
#endif
    dw_clk_on(UART_CLK_CTRL, true);
    dw_clk_update(UART_CLK_CTRL);

    {
        uint32_t actual_clk_hz = dw_clk_get(UART_CLK_CTRL);
        if (actual_clk_hz != 0u) {
            s_uart_clock_hz = actual_clk_hz;
        } else {
            s_uart_clock_hz = UART_CLOCK_HZ;
        }
    }
}

void bsp_uart_rx_irq_disable(void)
{
    uint32_t ier;

    ier = mmio_read(UART_BASE + UART_DLH_IER_OFFSET);
    ier &= ~(UART_IER_DATA_AVAIL | UART_IER_LINE_STATUS);
    mmio_write(UART_BASE + UART_DLH_IER_OFFSET, ier);
    s_uart_rx_irq_enabled = 0;
}

void bsp_uart_rx_irq_enable(void)
{
    uint32_t ier;

    if ((s_uart_initialized == 0) || (s_uart_rx_notify == (bsp_uart_rx_notify_t)0))
    {
        return;
    }

    ier = mmio_read(UART_BASE + UART_DLH_IER_OFFSET);
    ier |= (UART_IER_DATA_AVAIL | UART_IER_LINE_STATUS);
    mmio_write(UART_BASE + UART_DLH_IER_OFFSET, ier);
    s_uart_rx_irq_enabled = 1;
}

static void bsp_uart_irq_handler(void)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    uint32_t iir;
    uint32_t int_id;

    for (;;)
    {
        iir = mmio_read(UART_BASE + UART_IIR_FCR_OFFSET);
        if ((iir & UART_IIR_NO_INT) != 0u)
        {
            break;
        }

        int_id = iir & UART_IIR_INT_ID_MASK;
        if (int_id == UART_IIR_LINE_STATUS)
        {
            (void)mmio_read(UART_BASE + UART_LSR_OFFSET);
        }
        else if ((int_id == UART_IIR_DATA_AVAIL) || (int_id == UART_IIR_RX_TIMEOUT))
        {
            s_uart_rx_irq_count++;
            bsp_uart_rx_irq_disable();
            if (s_uart_rx_notify != (bsp_uart_rx_notify_t)0)
            {
                s_uart_rx_notify_count++;
                s_uart_rx_notify(s_uart_rx_notify_arg);
                xHigherPriorityTaskWoken = pdTRUE;
            }
            break;
        }
        else
        {
            break;
        }
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void bsp_uart_init(void)
{
    uint32_t divisor;
    uint32_t dlf;

    uart3_clock_init();

    divisor = uart_calc_divisor(s_uart_clock_hz, UART_BAUDRATE);
    dlf = uart_calc_dlf(s_uart_clock_hz, UART_BAUDRATE, divisor);
    if (dlf > 0x0Fu)
    {
        divisor++;
        dlf = 0u;
    }

    /* Disable UART interrupts while configuring. */
    mmio_write(UART_BASE + UART_DLH_IER_OFFSET, 0u);

    /* Configure divisor latch. */
    mmio_write(UART_BASE + UART_LCR_OFFSET, UART_LCR_DLAB | UART_LCR_WLEN_8);
    mmio_write(UART_BASE + UART_DLF_OFFSET, dlf);
    mmio_write(UART_BASE + UART_THR_DLL_OFFSET, divisor & 0xFFu);
    mmio_write(UART_BASE + UART_DLH_IER_OFFSET, (divisor >> 8) & 0xFFu);

    /* 8N1 and FIFO enable/reset. 1/2 FIFO trigger plus RX timeout coalesces short bursts. */
    mmio_write(UART_BASE + UART_LCR_OFFSET, UART_LCR_WLEN_8);
    mmio_write(UART_BASE + UART_IIR_FCR_OFFSET,
               UART_FCR_FIFO_EN | UART_FCR_RX_FIFO_RST | UART_FCR_TX_FIFO_RST | UART_FCR_RX_TRIG_1_2_FULL);
    mmio_write(UART_BASE + UART_MCR_OFFSET, 0u);

    s_uart_divisor = divisor;
    s_uart_dlf = dlf;
    s_uart_initialized = 1;
    s_uart_rx_irq_enabled = 0;
}

void bsp_uart_boot_puts(const char *text)
{
#if defined(U560_BOARD_BOOT_TRACE) && (U560_BOARD_BOOT_TRACE == 1)
    io_printf("%s", text);
#else
    (void)text;
#endif
}

void bsp_uart_putc(int c)
{
#if !defined(U560_BOARD_UART3_LOG_ENABLE) || (U560_BOARD_UART3_LOG_ENABLE == 1)
    uint32_t polls = 100000U;

    if (s_uart_initialized == 0)
    {
        return;
    }
    while ((mmio_read(UART_BASE + UART_LSR_OFFSET) & UART_LSR_THRE) == 0U)
    {
        if (--polls == 0U)
        {
            return;
        }
    }
    mmio_write(UART_BASE + UART_THR_DLL_OFFSET, (uint8_t)c);
#else
    (void)c;
#endif
}

static bsp_uart_write_mirror_t s_uart_write_mirror;

void bsp_uart_write_mirror_set(bsp_uart_write_mirror_t mirror)
{
    s_uart_write_mirror = mirror;
}

void bsp_uart_host_write(const uint8_t *buf, unsigned int len)
{
    for (unsigned int i = 0; i < len; i++) {
        uart_putc_raw(buf[i]);
    }
}

void bsp_uart_write_raw(const char *buf, int len)
{
    int i;

    if ((buf == (const char *)0) || (len <= 0))
    {
        return;
    }

    for (i = 0; i < len; i++)
    {
        bsp_uart_putc((unsigned char)buf[i]);
    }
}

void bsp_uart_write(const char *buf, int len)
{
    bsp_uart_write_mirror_t mirror = s_uart_write_mirror;
    int i;

    if ((buf == (const char *)0) || (len <= 0))
    {
        return;
    }

    /* Mirror first so the copy survives even if the UART write stalls. */
    if (mirror != (bsp_uart_write_mirror_t)0)
    {
        mirror(buf, len);
    }

    for (i = 0; i < len; i++)
    {
        bsp_uart_putc((unsigned char)buf[i]);
    }
}

int bsp_uart_getc_nonblock(char *out_ch)
{
    if (out_ch == (char *)0)
    {
        return 0;
    }

    if ((mmio_read(UART_BASE + UART_LSR_OFFSET) & UART_LSR_DR) == 0u)
    {
        return 0;
    }

    *out_ch = (char)(mmio_read(UART_BASE + UART_RBR_OFFSET) & 0xFFu);
    return 1;
}

int bsp_uart_rx_notify_register(bsp_uart_rx_notify_t notify, void *arg)
{
    s_uart_rx_notify = notify;
    s_uart_rx_notify_arg = arg;

    if (notify == (bsp_uart_rx_notify_t)0)
    {
        bsp_uart_rx_irq_disable();
        return 0;
    }

    bsp_uart_rx_irq_rearm();
    return 0;
}

void bsp_uart_rx_irq_rearm(void)
{
    if ((s_uart_initialized == 0) || (s_uart_rx_notify == (bsp_uart_rx_notify_t)0))
    {
        return;
    }

    bsp_gic_set_priority_trigger(UART3_IRQn, 0x90u, 0u);
    bsp_gic_set_target_cpu0(UART3_IRQn);
    bsp_gic_register_handler(UART3_IRQn, bsp_uart_irq_handler);
    bsp_gic_enable(UART3_IRQn);
    bsp_uart_rx_irq_enable();
}

void bsp_uart_get_diag(bsp_uart_diag_t *diag)
{
    if (diag == (bsp_uart_diag_t *)0)
    {
        return;
    }

    diag->base = UART_BASE;
    diag->clock_hz = s_uart_clock_hz;
    diag->baudrate = UART_BAUDRATE;
    diag->divisor = s_uart_divisor;
    diag->dlf = s_uart_dlf;
    diag->lcr = mmio_read(UART_BASE + UART_LCR_OFFSET);
    diag->lsr = mmio_read(UART_BASE + UART_LSR_OFFSET);
    diag->ier = mmio_read(UART_BASE + UART_DLH_IER_OFFSET);
    diag->iir = mmio_read(UART_BASE + UART_IIR_FCR_OFFSET);
    diag->irq_id = UART3_IRQn;
    diag->rx_irq_count = s_uart_rx_irq_count;
    diag->rx_notify_count = s_uart_rx_notify_count;
    diag->initialized = s_uart_initialized;
    diag->rx_irq_enabled = s_uart_rx_irq_enabled;
}
