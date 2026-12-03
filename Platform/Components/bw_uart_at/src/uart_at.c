/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uart_at.c
Description : AT command input from USB and AP diagnostics.
History:
***************************************************************************/

#include "uart_at.h"
#include "uart_at_cmd.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "runtime_power.h"
#include "sys_monitor.h"
#include "u560_at_broker.h"
#include "u560_mod.h"
#include "u560_vserial.h"
#include "usb_diag.h"

#include <string.h>

#define UART_AT_LINE_SIZE     U560_AT_BROKER_COMMAND_SIZE
#define UART_AT_CP_TIMEOUT_MS 60000U
#define UART_AT_CP_IDLE_MS    200U

typedef struct
{
    uint32_t session;
    uint32_t token;
    char line[ UART_AT_LINE_SIZE ];
} uart_at_diag_request_t;

static QueueHandle_t s_diag_queue;
static TaskHandle_t s_worker;

static int prvSessionValid( uint32_t session )
{
    uint32_t current;
    return u560_usb_session( &current ) && current == session;
}

static void prvWriteResponse( uint32_t session, int diag, uint32_t token, const char * text )
{
    const uint8_t * data = ( const uint8_t * ) text;
    size_t len = strlen( text );
    if( token != 0U )
    {
        ( void ) usb_diag_legacy_at_response_write( token, data, len );
        usb_diag_legacy_at_response_complete( token );
    }
    else if( diag )
    {
        ( void ) usb_diag_at_response_write( session, data, len );
    }
    else
    {
        TickType_t start = xTaskGetTickCount();
        while( len != 0U )
        {
            size_t chunk = len > 512U ? 512U : len;
            int sent = u560_usb_write( session, data, chunk );
            if( sent < 0 || xTaskGetTickCount() - start >= pdMS_TO_TICKS( 1000U ) )
            {
                break;
            }
            if( sent == 0 )
            {
                vTaskDelay( 1U );
                continue;
            }
            data += sent;
            len -= ( size_t ) sent;
        }
    }
}

static void prvExecute( char * line, uint32_t session, int diag, uint32_t token )
{
    char response[ UART_AT_LINE_SIZE + 8U ] = { 0 };
    if( !prvSessionValid( session ) )
    {
        if( token != 0U )
        {
            usb_diag_legacy_at_response_complete( token );
        }
        return;
    }
    uart_at_cmd_result_t result = uart_at_cmd_dispatch( line, response, UART_AT_LINE_SIZE );
    if( result == UART_AT_CMD_FORWARD )
    {
        if( u560_at_broker_send_wait( U560_VSERIAL_LINE_AT, line, UART_AT_CP_TIMEOUT_MS,
                                      UART_AT_CP_IDLE_MS, response, UART_AT_LINE_SIZE ) !=
            U560_AT_BROKER_SUCCESS || response[ 0 ] == '\0' )
        {
            result = UART_AT_CMD_ERROR;
        }
        else if( response[ strlen( response ) - 1U ] != '\n' )
        {
            strcat( response, "\r\n" );
        }
    }
    else if( result != UART_AT_CMD_ERROR )
    {
        strcat( response, "\r\nOK\r\n" );
    }
    prvWriteResponse( session, diag, token, result == UART_AT_CMD_ERROR ? "\r\nERROR\r\n" : response );

    /* Allow the DIAG task and USB IN endpoint to finish the acknowledgment. */
    if( result == UART_AT_CMD_REBOOT || result == UART_AT_CMD_RESET )
    {
        vTaskDelay( pdMS_TO_TICKS( 500U ) );
        if( result == UART_AT_CMD_RESET )
        {
            factory_reset_reboot();
        }
        else if( sys_monitor_silent_reboot() != 0 )
        {
            u560_log_printf( U560_LOG_AT, U560_LOG_ERROR, "AT reboot request failed" );
        }
    }
}

static void prvProcessUsb( void )
{
    static char line[ UART_AT_LINE_SIZE ];
    static size_t used;
    static int discard;
    static uint32_t line_session;
    uint8_t packet[ 512 ];
    uint32_t session;
    if( !u560_usb_session( &session ) )
    {
        return;
    }
    if( line_session != session )
    {
        line_session = session;
        used = 0U;
        discard = 0;
    }
    int count = u560_usb_read( session, packet, sizeof( packet ) );
    for( int i = 0; i < count; i++ )
    {
        if( packet[ i ] == '\r' || packet[ i ] == '\n' )
        {
            if( discard )
            {
                prvWriteResponse( session, 0, 0U, "\r\nERROR\r\n" );
            }
            else if( used != 0U )
            {
                line[ used ] = '\0';
                prvExecute( line, session, 0, 0U );
            }
            used = 0U;
            discard = 0;
        }
        else if( packet[ i ] == 0U || used == sizeof( line ) - 1U )
        {
            discard = 1;
        }
        else if( !discard )
        {
            line[ used++ ] = ( char ) packet[ i ];
        }
    }
}

static void prvTask( void * arg )
{
    uart_at_diag_request_t request;
    ( void ) arg;
    for( ;; )
    {
        prvProcessUsb();
        if( xQueueReceive( s_diag_queue, &request, 0U ) == pdPASS )
        {
            prvExecute( request.line, request.session, 1, request.token );
            continue;
        }
        ( void ) ulTaskNotifyTake( pdTRUE, portMAX_DELAY );
    }
}

int uart_at_init( void )
{
    uart_at_cplog_restore();
    s_diag_queue = xQueueCreate( 4U, sizeof( uart_at_diag_request_t ) );
    if( s_diag_queue == NULL )
    {
        return -1;
    }
    if( xTaskCreate( prvTask, "uart_at", configMINIMAL_STACK_SIZE * 8U, NULL,
                     tskIDLE_PRIORITY + 3U, &s_worker ) != pdPASS )
    {
        vQueueDelete( s_diag_queue );
        s_diag_queue = NULL;
        return -1;
    }
    return 0;
}

void uart_at_on_usb_rx_from_isr( void )
{
    BaseType_t woken = pdFALSE;
    if( s_worker != NULL )
    {
        vTaskNotifyGiveFromISR( s_worker, &woken );
        portYIELD_FROM_ISR( woken );
    }
}

int uart_at_on_diag_line( const char * line, size_t length, uint32_t token )
{
    uart_at_diag_request_t request;
    if( s_worker == NULL || line == NULL || length >= sizeof( request.line ) ||
        !u560_usb_session( &request.session ) )
    {
        return -1;
    }
    /* Legacy tools may count a trailing NUL or CR/LF in the payload length. */
    while( length > 0U && ( line[ length - 1U ] == '\0' || line[ length - 1U ] == '\r' ||
                            line[ length - 1U ] == '\n' ) )
    {
        length--;
    }
    if( length == 0U || memchr( line, '\0', length ) || memchr( line, '\r', length ) ||
        memchr( line, '\n', length ) )
    {
        return -1;
    }
    memcpy( request.line, line, length );
    request.line[ length ] = '\0';
    request.token = token;
    if( xQueueSend( s_diag_queue, &request, 0U ) != pdPASS )
    {
        return -1;
    }
    xTaskNotifyGive( s_worker );
    return 0;
}
