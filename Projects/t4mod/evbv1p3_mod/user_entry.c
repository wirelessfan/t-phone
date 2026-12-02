#include "user_entry.h"
#include "t4mod_product.h"
#include "board_config.h"
#include "u560_mod.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "u560_5gnet.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#if ENABLE_U560_CONTROL_PLANE
#define PDP_CID         1
#define AT_TIMEOUT_MS   3000U
#define AT_REPLY_SIZE   512U
#define SET_PDP         "AT+CGDCONT=1,\"IPV4V6\",\"" U560_BOARD_PDP_APN "\""
#define ACTIVATE_PDP    "AT+CGDATA=\"PPP\",1"
#define CP_STATUS_CHANGED  ( 1UL << 0 )
#define CP_PDP_CHANGED     ( 1UL << 1 )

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

static int prvNetworkRegistered( char * reply )
{
    return prvRegistered( "AT+CEREG?", "+CEREG:", reply ) ||
           prvRegistered( "AT+C5GREG?", "+C5GREG:", reply );
}

#if U560_ENABLE_NETWORK_LED_SAMPLE
static volatile BaseType_t xNetworkRegistered;

static void prvUpdateLeds( TimerHandle_t xTimer )
{
    static BaseType_t xGreenOn;
    BaseType_t xRegistered = xNetworkRegistered;

    ( void ) xTimer;
#if ENABLE_U560_NETWORK_5GNET
    static uint64_t ullPreviousTotal;
    uint64_t ullTotal = u560_5gnet_get_total_bytes();

    xGreenOn = xRegistered && ( ullTotal == ullPreviousTotal || !xGreenOn );
    ullPreviousTotal = ullTotal;
#else
    xGreenOn = xRegistered;
#endif
    if( xRegistered )
    {
        ( void ) u560_gpio_write( U560_BOARD_LED_RED_GPIO, 0 );
        ( void ) u560_gpio_write( U560_BOARD_LED_GREEN_GPIO, xGreenOn );
    }
    else
    {
        ( void ) u560_gpio_write( U560_BOARD_LED_GREEN_GPIO, 0 );
        ( void ) u560_gpio_write( U560_BOARD_LED_RED_GPIO, 1 );
    }
}

static void prvStartLeds( void )
{
    t4mod_product_init_network_leds();

    TimerHandle_t xTimer = xTimerCreate( "net-led", pdMS_TO_TICKS( 200U ), pdTRUE, NULL, prvUpdateLeds );
    if( xTimer == NULL || xTimerStart( xTimer, portMAX_DELAY ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start network LED timer" );
    }
}
#endif

static void prvCpUrc( int iLine, const char * pcText, void * pvTask )
{
    uint32_t ulEvents = 0U;

    ( void ) iLine;
    /* A broker frame may contain multiple CR/LF-delimited indications. */
    if( strstr( pcText, "+CPIN:" ) || strstr( pcText, "+CEREG:" ) || strstr( pcText, "+C5GREG:" ) )
    {
        ulEvents |= CP_STATUS_CHANGED;
    }
    if( strstr( pcText, "+CGEV:" ) )
    {
        ulEvents |= CP_PDP_CHANGED;
    }
    if( ulEvents != 0U )
    {
        ( void ) xTaskNotify( ( TaskHandle_t ) pvTask, ulEvents, eSetBits );
    }
}

static void prvCpStatusTask( void * pvArg )
{
    char cReply[ AT_REPLY_SIZE ];
    int iLastSim = -1, iLastRegistered = -1;
    uint32_t ulEvents = 0U;

    ( void ) pvArg;
    u560_at_on_urc( prvCpUrc, xTaskGetCurrentTaskHandle() );
    ( void ) prvCommand( "AT+CEREG=1", AT_TIMEOUT_MS, cReply );
    ( void ) prvCommand( "AT+C5GREG=1", AT_TIMEOUT_MS, cReply );
    ( void ) prvCommand( "AT+CGEREP=1,0", AT_TIMEOUT_MS, cReply );

    for( ;; )
    {
        int iSimReady = prvCommand( "AT+CPIN?", AT_TIMEOUT_MS, cReply ) &&
                        strcasecmp( prvSimValue( cReply ), "READY" ) == 0;
        int iRegistered = iSimReady && prvNetworkRegistered( cReply );
#if U560_ENABLE_NETWORK_LED_SAMPLE
        xNetworkRegistered = iRegistered;
#endif
        if( iSimReady != iLastSim || iRegistered != iLastRegistered )
        {
            u560_log_printf( U560_LOG_MODEM, U560_LOG_INFO, "SIM ready=%d, network registered=%d",
                             iSimReady, iRegistered );
            iLastSim = iSimReady;
            iLastRegistered = iRegistered;
        }
        if( ( ulEvents & CP_PDP_CHANGED ) && prvCommand( "AT+CGACT?", AT_TIMEOUT_MS, cReply ) )
        {
            u560_log_printf( U560_LOG_MODEM, U560_LOG_INFO, "PDP contexts: %s", cReply );
        }
        /* Also refresh if the CP omits an indication. */
        ( void ) xTaskNotifyWait( 0U, UINT32_MAX, &ulEvents, pdMS_TO_TICKS( 30000U ) );
    }
}

#if ENABLE_U560_NETWORK_5GNET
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
        if( prvNetworkRegistered( reply ) )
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
#endif

void t4mod_product_user_entry(void)
{
#if ENABLE_U560_CONTROL_PLANE
    if( u560_get_factory_mode() != 0 )
    {
        return;
    }

#if U560_ENABLE_NETWORK_LED_SAMPLE
    prvStartLeds();
#endif
    if( xTaskCreate( prvCpStatusTask, "cp-status", 4096U / sizeof( StackType_t ), NULL, 3U, NULL ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start CP status task" );
    }
#if ENABLE_U560_NETWORK_5GNET
    if( xTaskCreate( prvDialTask, "pdp", 4096U / sizeof( StackType_t ), NULL, 3U, NULL ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start PDP setup task" );
    }
#endif
#endif
}
