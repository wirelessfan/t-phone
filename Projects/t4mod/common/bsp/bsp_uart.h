/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bsp_uart.h
Description : Board UART initialization and console I/O.
History:
***************************************************************************/

#ifndef BSP_UART_H
#define BSP_UART_H
#include <stdint.h>
void bsp_uart_host_write(const uint8_t *buf, unsigned int len);

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    unsigned int base;
    unsigned int clock_hz;
    unsigned int baudrate;
    unsigned int divisor;
    unsigned int dlf;
    unsigned int lcr;
    unsigned int lsr;
    unsigned int ier;
    unsigned int iir;
    unsigned int irq_id;
    unsigned int rx_irq_count;
    unsigned int rx_notify_count;
    int initialized;
    int rx_irq_enabled;
} bsp_uart_diag_t;

typedef void (*bsp_uart_rx_notify_t)(void *arg);

void bsp_uart_init(void);
void bsp_uart_boot_puts(const char *text);
void bsp_uart_putc(int c);
void bsp_uart_write(const char *buf, int len);
void bsp_uart_write_raw(const char *buf, int len);

typedef void (*bsp_uart_write_mirror_t)(const char *buf, int len);
/* Mirror hook sees bsp_uart_write traffic; panic paths use bsp_uart_write_raw. */
void bsp_uart_write_mirror_set(bsp_uart_write_mirror_t mirror);
int bsp_uart_getc_nonblock(char *out_ch);
int bsp_uart_rx_notify_register(bsp_uart_rx_notify_t notify, void *arg);
void bsp_uart_rx_irq_rearm(void);
void bsp_uart_rx_irq_enable(void);
void bsp_uart_rx_irq_disable(void);
void bsp_uart_get_diag(bsp_uart_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* BSP_UART_H */
