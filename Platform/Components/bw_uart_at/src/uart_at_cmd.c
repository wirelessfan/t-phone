/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : uart_at_cmd.c
Description : Local AT command handling and modem command forwarding.
History:
***************************************************************************/

#include "uart_at_cmd.h"
#include "mem_share.h"
#include "runtime_power.h"
#include "u560_mod.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define CPLOG_CONFIG_PATH "/mod_cplog.cfg"
#define CPLOG_MODULE_COUNT ( CHIP_PS_LOG_FILTER_COUNT + 1U )

static const char * const s_modules[ CPLOG_MODULE_COUNT ] = { "L2", "RRC", "NAS", "PLATFORM", "PHY" };

static int prvLevelValid( size_t module, unsigned long level )
{
    if( module == CHIP_PS_LOG_FILTER_COUNT )
    {
        return level == CHIP_PHY_LOG_FILTER_DISABLE || level == CHIP_PHY_LOG_FILTER_ENABLE;
    }
    return level == 0U || level == CHIP_LOG_FILTER_HIGH_LEVEL ||
           level == CHIP_LOG_FILTER_MIDDLE_LEVEL || level == CHIP_LOG_FILTER_LOW_LEVEL;
}

static volatile int16_t * prvGate( size_t module )
{
    volatile chip_common_mem_share_ctl_t * shared = getChipCommonMemShrCtrl();
    return module == CHIP_PS_LOG_FILTER_COUNT ? &shared->phy_level_gate : &shared->ps_level_gate[ module ];
}

void uart_at_cplog_restore( void )
{
    uint8_t levels[ CPLOG_MODULE_COUNT ];
    if( u560_data_read( CPLOG_CONFIG_PATH, levels, sizeof( levels ) ) != sizeof( levels ) )
    {
        return;
    }
    for( size_t i = 0U; i < CPLOG_MODULE_COUNT; i++ )
    {
        if( !prvLevelValid( i, levels[ i ] ) )
        {
            return;
        }
    }
    for( size_t i = 0U; i < CPLOG_MODULE_COUNT; i++ )
    {
        *prvGate( i ) = levels[ i ];
    }
}

static char * prvTrim( char * text )
{
    while( isspace( ( unsigned char ) *text ) )
    {
        text++;
    }
    size_t len = strlen( text );
    while( len > 0U && isspace( ( unsigned char ) text[ len - 1U ] ) )
    {
        text[ --len ] = '\0';
    }
    return text;
}

static uart_at_cmd_result_t prvSetLevel( char * args )
{
    char * comma = strchr( args, ',' );
    if( comma == NULL )
    {
        return UART_AT_CMD_ERROR;
    }
    *comma = '\0';
    char * module = prvTrim( args );
    size_t len = strlen( module );
    if( len >= 2U && module[ 0 ] == '"' && module[ len - 1U ] == '"' )
    {
        module[ len - 1U ] = '\0';
        module++;
    }
    char * value = prvTrim( comma + 1 );
    char * end;
    if( !isdigit( ( unsigned char ) *value ) )
    {
        return UART_AT_CMD_ERROR;
    }
    unsigned long level = strtoul( value, &end, strncasecmp( value, "0x", 2U ) == 0 ? 16 : 10 );
    size_t index = 0U;
    while( index < CPLOG_MODULE_COUNT && strcasecmp( module, s_modules[ index ] ) != 0 )
    {
        index++;
    }
    if( *end != '\0' || index == CPLOG_MODULE_COUNT || !prvLevelValid( index, level ) )
    {
        return UART_AT_CMD_ERROR;
    }
    uint8_t levels[ CPLOG_MODULE_COUNT ];
    for( size_t i = 0U; i < CPLOG_MODULE_COUNT; i++ )
    {
        levels[ i ] = ( uint8_t ) *prvGate( i );
    }
    levels[ index ] = ( uint8_t ) level;
    if( u560_data_write( CPLOG_CONFIG_PATH, levels, sizeof( levels ) ) != sizeof( levels ) )
    {
        return UART_AT_CMD_ERROR;
    }
    *prvGate( index ) = ( int16_t ) level;
    return UART_AT_CMD_OK;
}

static uart_at_cmd_result_t prvCplogLevel( char * args, char * response, size_t capacity )
{
    if( strcmp( args, "?" ) == 0 )
    {
        size_t used = 0U;
        for( size_t i = 0U; i < CPLOG_MODULE_COUNT; i++ )
        {
            int n = snprintf( response + used, capacity - used, "\r\n^CPLOGLEVEL:%s,0x%X\r\n",
                              s_modules[ i ], ( unsigned int ) *prvGate( i ) );
            if( n < 0 || ( size_t ) n >= capacity - used )
            {
                return UART_AT_CMD_ERROR;
            }
            used += ( size_t ) n;
        }
    }
    else if( strcmp( args, "=?" ) == 0 )
    {
        int n = snprintf( response, capacity,
                          "\r\n^CPLOGLEVEL: (\"L2\",\"RRC\",\"NAS\",\"PLATFORM\"),(0x0,0x7,0x1F,0x7F);(\"PHY\"),(0x0,0x3F)\r\n" );
        if( n < 0 || ( size_t ) n >= capacity )
        {
            return UART_AT_CMD_ERROR;
        }
    }
    else if( *args == '=' )
    {
        return prvSetLevel( args + 1 );
    }
    else
    {
        return UART_AT_CMD_ERROR;
    }
    return UART_AT_CMD_OK;
}

uart_at_cmd_result_t uart_at_cmd_dispatch( char * line, char * response, size_t capacity )
{
    while( isspace( ( unsigned char ) *line ) )
    {
        line++;
    }
    if( strncasecmp( line, "AT", 2U ) != 0 )
    {
        return UART_AT_CMD_ERROR;
    }

    char * name = line + 2;
    size_t len = strcspn( name, "=? \t" );
    char * args = name + len;
    if( len == sizeof( "^CPLOGLEVEL" ) - 1U && strncasecmp( name, "^CPLOGLEVEL", len ) == 0 )
    {
        return prvCplogLevel( prvTrim( args ), response, capacity );
    }
    if( len == sizeof( "+REBOOT" ) - 1U && strncasecmp( name, "+REBOOT", len ) == 0 )
    {
        return *prvTrim( args ) == '\0' ? UART_AT_CMD_REBOOT : UART_AT_CMD_ERROR;
    }
    if( len == sizeof( "+RESET" ) - 1U && strncasecmp( name, "+RESET", len ) == 0 )
    {
        if( *prvTrim( args ) != '\0' || factory_reset_mark_pending() != 0 )
        {
            return UART_AT_CMD_ERROR;
        }
        return UART_AT_CMD_RESET;
    }
    return UART_AT_CMD_FORWARD;
}
