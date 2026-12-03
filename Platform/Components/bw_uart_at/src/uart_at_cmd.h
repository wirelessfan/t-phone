/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uart_at_cmd.h
Description : Local AT command handling and modem command forwarding.
History:
***************************************************************************/

#ifndef UART_AT_CMD_H
#define UART_AT_CMD_H

#include <stddef.h>

typedef enum
{
    UART_AT_CMD_OK,
    UART_AT_CMD_ERROR,
    UART_AT_CMD_FORWARD,
    UART_AT_CMD_REBOOT,
    UART_AT_CMD_RESET
} uart_at_cmd_result_t;

void uart_at_cplog_restore( void );
uart_at_cmd_result_t uart_at_cmd_dispatch( char * line, char * response, size_t capacity );

#endif
