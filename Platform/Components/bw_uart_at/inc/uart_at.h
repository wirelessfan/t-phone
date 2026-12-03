/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uart_at.h
Description : AT command input from USB and AP diagnostics.
History:
***************************************************************************/

#ifndef UART_AT_H
#define UART_AT_H

#include <stddef.h>
#include <stdint.h>

int uart_at_init( void );
void uart_at_on_usb_rx_from_isr( void );
/* A nonzero token identifies a legacy PLAT/AT request. */
int uart_at_on_diag_line( const char * line, size_t length, uint32_t token );

#endif
