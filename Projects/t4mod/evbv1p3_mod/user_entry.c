#include "user_entry.h"
#include "board_config.h"
#include "u560_mod.h"
#include "FreeRTOS.h"
#include "task.h"
#include "u560_5gnet.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#if ENABLE_U560_CONTROL_PLANE && ENABLE_U560_NETWORK_5GNET
#define PDP_CID         1
#define AT_TIMEOUT_MS   3000U
#define AT_REPLY_SIZE   512U
#define SET_PDP         "AT+CGDCONT=1,\"IPV4V6\",\"" U560_BOARD_PDP_APN "\""
#define ACTIVATE_PDP    "AT+CGDATA=\"PPP\",1"

static int prvCommand( const char * command, uint32_t timeout, char * reply )
{
    if( u560_at_command( command, timeout, reply, AT_REPLY_SIZE ) != 0 )
    {
        reply[0] = '\0';
        return 0;
    }

    size_t end = strlen( reply );
    while( end > 0U && strchr( "\r\n \t", reply[ end - 1U ] ) != NULL )
    {
        reply[ --end ] = '\0';
    }
    const char * final = reply + end;
    while( final > reply && final[ -1 ] != '\r' && final[ -1 ] != '\n' )
    {
        final--;
    }
    return strcmp( final, "OK" ) == 0 ||
           ( strcmp( command, ACTIVATE_PDP ) == 0 &&
             ( strcmp( final, "CONNECT" ) == 0 || strncmp( final, "CONNECT ", 8U ) == 0 ) );
}

static const char * prvSimValue( char * reply )
{
    char * value = strstr( reply, "+CME ERROR:" );
    if( value == NULL )
    {
        value = strstr( reply, "+CPIN:" );
    }
    if( value == NULL )
    {
        return "";
    }
    value = strchr( value, ':' ) + 1;
    value += strspn( value, " \t" );
    size_t len = strcspn( value, "\r\n" );
    while( len > 0U && ( value[len - 1U] == ' ' || value[len - 1U] == '\t' ) )
    {
        len--;
    }
    value[len] = '\0';
    return value;
}

static const char * prvSimBlocker( const char * value )
{
    if( strcmp( value, "10" ) == 0 || strcasecmp( value, "SIM not inserted" ) == 0 ||
        strcasecmp( value, "not inserted" ) == 0 )
    {
        return "SIM not inserted";
    }
    if( strcmp( value, "11" ) == 0 || strcasecmp( value, "SIM PIN" ) == 0 ||
        strcasecmp( value, "SIM PIN required" ) == 0 )
    {
        return "SIM PIN required";
    }
    if( strcmp( value, "12" ) == 0 || strcasecmp( value, "SIM PUK" ) == 0 ||
        strcasecmp( value, "SIM PUK required" ) == 0 )
    {
        return "SIM PUK required";
    }
    return NULL;
}

static const char * prvWaitForSim( char * reply )
{
    for( unsigned int attempt = 0; attempt < 10U; attempt++ )
    {
        if( attempt != 0U )
        {
            vTaskDelay( pdMS_TO_TICKS( 1000U ) );
        }
        int ok = prvCommand( "AT+CPIN?", AT_TIMEOUT_MS, reply );
        const char * value = prvSimValue( reply );
        if( ok && strcasecmp( value, "READY" ) == 0 )
        {
            return NULL;
        }
        const char * reason = prvSimBlocker( value );
        if( reason != NULL )
        {
            return reason;
        }
    }
    return "SIM readiness timeout";
}

static int prvRegistered( const char * command, const char * prefix, char * reply )
{
    int status;
    if( !prvCommand( command, AT_TIMEOUT_MS, reply ) )
    {
        return 0;
    }
    const char * line = strstr( reply, prefix );
    return line != NULL && sscanf( line + strlen( prefix ), " %*d , %d", &status ) == 1 &&
           ( status == 1 || status == 5 );
}

static int prvApplyAddresses( char * reply, int allow_single )
{
    char * line = strstr( reply, "+CGPADDR:" );
    int cid, offset = 0;
    if( line == NULL || sscanf( line, "+CGPADDR: %d ,%n", &cid, &offset ) != 1 ||
        cid != PDP_CID || offset == 0 )
    {
        return 0;
    }
    char * field = line + offset;
    field[ strcspn( field, "\r\n" ) ] = '\0';
    const char * ipv4 = "";
    const char * ipv6 = "";
    while( *field != '\0' )
    {
        char * next = strchr( field, ',' );
        if( next != NULL )
        {
            *next++ = '\0';
        }
        field += strspn( field, " \t\"" );
        field[ strcspn( field, " \t\"" ) ] = '\0';
        size_t len = strlen( field );
        if( len != strspn( field, "0.:" ) )
        {
            unsigned int dots = 0;
            for( size_t i = 0; i < len; i++ )
            {
                dots += ( field[i] == '.' );
            }
            if( strchr( field, ':' ) != NULL || dots == 15U )
            {
                ipv6 = field;
            }
            else if( dots == 3U )
            {
                ipv4 = field;
            }
        }
        if( next == NULL )
        {
            break;
        }
        field = next;
    }
    if( ( *ipv4 == '\0' && *ipv6 == '\0' ) ||
        ( !allow_single && ( *ipv4 == '\0' || *ipv6 == '\0' ) ) )
    {
        return 0;
    }

    unsigned int applied = u560_5gnet_apply_addresses( ipv4, ipv6 );
    if( applied == 0U || ( !allow_single && applied != ( U560_5GNET_IPV4 | U560_5GNET_IPV6 ) ) )
    {
        return 0;
    }
    u560_log_printf( U560_LOG_MODEM, U560_LOG_INFO, "PDP %d ready: IPv4=%s IPv6=%s",
                     cid, ( applied & U560_5GNET_IPV4 ) ? ipv4 : "",
                     ( applied & U560_5GNET_IPV6 ) ? ipv6 : "" );
    return 1;
}

static const char * prvConnect( void )
{
    char reply[ AT_REPLY_SIZE ];
    unsigned int attempt;
    ( void ) prvCommand( "AT+CMEE=2", AT_TIMEOUT_MS, reply );
    for( attempt = 0; attempt < 10U; attempt++ )
    {
        if( prvCommand( "AT+CFUN=1", 10000U, reply ) )
        {
            break;
        }
        const char * reason = prvSimBlocker( prvSimValue( reply ) );
        if( reason != NULL )
        {
            return reason;
        }
        vTaskDelay( pdMS_TO_TICKS( 1000U ) );
    }
    if( attempt == 10U )
    {
        return "CFUN=1";
    }

    const char * sim_issue = prvWaitForSim( reply );
    if( sim_issue != NULL )
    {
        return sim_issue;
    }

    for( attempt = 0; attempt < 60U; attempt++ )
    {
        if( prvRegistered( "AT+CEREG?", "+CEREG:", reply ) ||
            prvRegistered( "AT+C5GREG?", "+C5GREG:", reply ) )
        {
            break;
        }
        vTaskDelay( pdMS_TO_TICKS( 2000U ) );
    }
    if( attempt == 60U )
    {
        return "network registration";
    }

    /* An automatically attached context may reject redefinition while active. */
    if( !prvCommand( SET_PDP, AT_TIMEOUT_MS, reply ) )
    {
        if( strstr( reply, "ERROR" ) == NULL ||
            !prvCommand( "AT+CGACT=0,1", 20000U, reply ) ||
            !prvCommand( SET_PDP, AT_TIMEOUT_MS, reply ) )
        {
            return "CGDCONT";
        }
    }
    if( !prvCommand( ACTIVATE_PDP, 20000U, reply ) )
    {
        return "CGDATA";
    }
    for( attempt = 0; attempt < 20U; attempt++ )
    {
        if( prvCommand( "AT+CGPADDR=1", AT_TIMEOUT_MS, reply ) &&
            prvApplyAddresses( reply, attempt >= 5U ) )
        {
            return NULL;
        }
        vTaskDelay( pdMS_TO_TICKS( 1000U ) );
    }
    return "PDP addresses";
}

static void prvDialTask( void * arg )
{
    ( void ) arg;
    const char * failed = prvConnect();
    if( failed != NULL )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "PDP setup stopped: %s", failed );
    }
    vTaskDelete( NULL );
}

#endif

void t4mod_product_user_entry(void)
{
#if ENABLE_U560_CONTROL_PLANE && ENABLE_U560_NETWORK_5GNET
    /* Sample code: start automatic PDP dialing only in normal mode. */
    if( u560_get_factory_mode() != 0 )
    {
        return;
    }

    if( xTaskCreate( prvDialTask, "pdp", 4096U / sizeof( StackType_t ), NULL, 3U, NULL ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start PDP setup task" );
    }
#endif
}
