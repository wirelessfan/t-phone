/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : user_entry.c
Description : Reference application startup and cellular connection management.
History:
***************************************************************************/

#include "user_entry.h"
#include "t4mod_product.h"
#include "board_config.h"
#include "u560_mod.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "u560_5gnet.h"
#include "AtcTafComm.h"
#include "AtcTafGenIf.h"
#include "bwCmiExt.h"
#if defined(ENABLE_U560_TPHONE) && (ENABLE_U560_TPHONE == 1)
#include "tphone_app.h"
#endif

#include <stdio.h>
#include <string.h>
#include <strings.h>


#if ENABLE_U560_CONTROL_PLANE
#define PDP_CID         1
#define AT_TIMEOUT_MS   3000U
#define AT_REPLY_SIZE   512U
#define SET_PDP         "AT+CGDCONT=1,\"IPV4V6\",\"" U560_BOARD_PDP_APN "\""
#define ACTIVATE_PDP    "AT+CGDATA=\"PPP\",1"
#define CP_REFRESH       ( 1UL << 0 )
#define CP_PDP_DOWN      ( 1UL << 1 )
#define CP_SIM_ABSENT    ( 1UL << 2 )
#define CP_DETACHED      ( 1UL << 3 )
#define CP_POLL_MS       30000U

enum { SIM_UNKNOWN = -1, SIM_PENDING, SIM_READY, SIM_ABSENT };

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

static int prvSimAbsent( const char * value )
{
    static const char * const absent[] = { "10", "SIM not inserted", "not inserted", "ABSENT" };
    value += strspn( value, " \t" );
    size_t len = strcspn( value, "\r\n" );
    while( len > 0U && ( value[len - 1U] == ' ' || value[len - 1U] == '\t' ) )
    {
        len--;
    }
    for( size_t i = 0; i < sizeof( absent ) / sizeof( absent[0] ); i++ )
    {
        if( len == strlen( absent[i] ) && strncasecmp( value, absent[i], len ) == 0 )
        {
            return 1;
        }
    }
    return 0;
}

static const char * prvSimBlocker( const char * value )
{
    if( prvSimAbsent( value ) )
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

static int prvReadSimState( char * reply, const char ** value )
{
    int ok = prvCommand( "AT+CPIN?", AT_TIMEOUT_MS, reply );
    *value = prvSimValue( reply );
    const char * reason = prvSimBlocker( *value );
    if( reason != NULL )
    {
        *value = reason;
        return prvSimAbsent( reason ) ? SIM_ABSENT : SIM_PENDING;
    }
    if( ok && **value != '\0' )
    {
        return strcasecmp( *value, "READY" ) == 0 ? SIM_READY : SIM_PENDING;
    }
    return SIM_UNKNOWN;
}

static void prvRegistered( const char * command, const char * prefix, char * reply, int * registered )
{
    int status;
    if( prvCommand( command, AT_TIMEOUT_MS, reply ) )
    {
        const char * line = strstr( reply, prefix );
        if( line != NULL && sscanf( line + strlen( prefix ), " %*d , %d", &status ) == 1 )
        {
            *registered = ( status == 1 || status == 5 );
        }
    }
}

static int prvNetworkRegistered( char * reply, int * lte, int * nr )
{
    prvRegistered( "AT+CEREG?", "+CEREG:", reply, lte );
    prvRegistered( "AT+C5GREG?", "+C5GREG:", reply, nr );
    return *lte > *nr ? *lte : *nr;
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
    if( strstr( pcText, "+CEREG:" ) || strstr( pcText, "+C5GREG:" ) )
    {
        ulEvents |= CP_REFRESH;
    }
    const char * event = pcText;
    while( ( event = strstr( event, "+CPIN:" ) ) != NULL )
    {
        event += strlen( "+CPIN:" );
        ulEvents |= CP_REFRESH;
        if( prvSimAbsent( event ) )
        {
            ulEvents |= CP_SIM_ABSENT | CP_DETACHED | CP_PDP_DOWN;
        }
    }
    event = pcText;
    while( ( event = strstr( event, "+CGEV:" ) ) != NULL )
    {
        ulEvents |= CP_REFRESH;
        event += strlen( "+CGEV:" );
        event += strspn( event, " \t" );
        if( strncmp( event, "NW ", 3U ) == 0 || strncmp( event, "ME ", 3U ) == 0 )
        {
            int cid;
            event += 3;
            if( strncmp( event, "DETACH", 6U ) == 0 )
            {
                ulEvents |= CP_DETACHED | CP_PDP_DOWN;
            }
            else if( sscanf( event, "PDN DEACT %d", &cid ) == 1 && cid == PDP_CID )
            {
                ulEvents |= CP_PDP_DOWN;
            }
        }
    }
    if( ulEvents != 0U )
    {
        ( void ) xTaskNotify( ( TaskHandle_t ) pvTask, ulEvents, eSetBits );
    }
}

static int prvPdpActive( char * reply )
{
    if( !prvCommand( "AT+CGACT?", AT_TIMEOUT_MS, reply ) )
    {
        return -1;
    }
    const char * line = reply;
    line += strspn( line, " \t\r\n" );
    if( strncmp( line, "AT+CGACT?", 9U ) == 0 )
    {
        line += 9;
        line += strspn( line, " \t\r\n" );
    }
    int active = strcmp( line, "OK" ) == 0 ? 0 : -1;
    while( ( line = strstr( line, "+CGACT:" ) ) != NULL )
    {
        int cid, state;
        line += strlen( "+CGACT:" );
        if( sscanf( line, " %d , %d", &cid, &state ) != 2 || ( state != 0 && state != 1 ) )
        {
            return -1;
        }
        if( cid == PDP_CID )
        {
            return state;
        }
        active = 0;
    }
    return active;
}

#if ENABLE_U560_NETWORK_5GNET
static int prvApplyAddresses( char * reply, int allow_single, unsigned int * installed )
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
    if( applied != 0U )
    {
        *installed = applied;
    }
    return applied == ( ( *ipv4 ? U560_5GNET_IPV4 : 0U ) | ( *ipv6 ? U560_5GNET_IPV6 : 0U ) );
}

static int prvActivatePdp( char * reply )
{
    if( !prvCommand( SET_PDP, AT_TIMEOUT_MS, reply ) )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_INFO, "PDP %d setup failed at CGDCONT", PDP_CID );
        return 0;
    }
    if( !prvCommand( ACTIVATE_PDP, 20000U, reply ) )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_INFO, "PDP %d setup failed at CGDATA", PDP_CID );
        return 0;
    }
    return 1;
}


static void demo_CmeeCnf(UCHAR *msg_ptr, UINT32 msg_len)
{
    // do nothing
}

static void demo_CfunCnf(UCHAR *msg_ptr, UINT32 msg_len)
{
    /* step 3: active PDP if CFUN1 success */
}

const AtCallBackFuncTable   atCallBackFuncTable[] = 
{
    {D_AT_EVENT_CMEE_CNF,      demo_CmeeCnf},
    {D_AT_EVENT_CFUN_CNF,      demo_CfunCnf}
};

static void demo_sendCmee(int errMod)
{
    ST_ATC_CMEE_PARAMETER    req;

    memset(&req, 0, sizeof(req));
    req.ucValue = errMod;

    bwCmiReq(1, D_AT_EVENT_CMEE, (UCHAR *)&req, sizeof(ST_ATC_CMEE_PARAMETER));

    return;
}

static void demo_sendCfun(int funValue, int resetValue)
{
    ST_ATC_CFUN_PARAMETER    req;

    memset(&req, 0, sizeof(req));
    req.ucFun = funValue;
    req.ucRst = resetValue;

    bwCmiReq(2, D_AT_EVENT_CFUN, (UCHAR *)&req, sizeof(ST_ATC_CFUN_PARAMETER));

    return;
}

static void prvConnect_mpc( void )
{
      /* step 1: send CMEE msg */
      demo_sendCmee(1);

      /* step 2: send CFUN1 */
      demo_sendCfun(1, 0);

      /* Note: PDP activation is in step 3. Step 3 is in CFUN1`s confirm msg handler function. */
}

#endif

static void prvCpStatusTask( void * pvArg )
{
    char reply[ AT_REPLY_SIZE ];
    int sim = SIM_UNKNOWN, registered = -1, lastActive = -1;
    int lte = -1, nr = -1;
    uint32_t events = CP_REFRESH;
#if ENABLE_U560_NETWORK_5GNET
    unsigned int attempts = 0U;
    unsigned int installed = 0U;
    int radioEnabled = 0, dialPending = 0;
    TickType_t lastDial = 0U;
#endif

    ( void ) pvArg;
    u560_at_on_urc( prvCpUrc, xTaskGetCurrentTaskHandle() );
#if ENABLE_U560_NETWORK_5GNET
    ( void ) prvCommand( "AT+CMEE=2", AT_TIMEOUT_MS, reply );
#endif
    ( void ) prvCommand( "AT+CEREG=1", AT_TIMEOUT_MS, reply );
    ( void ) prvCommand( "AT+C5GREG=1", AT_TIMEOUT_MS, reply );
    ( void ) prvCommand( "AT+CGEREP=1,0", AT_TIMEOUT_MS, reply );

    for( ;; )
    {
        uint32_t waitMs = CP_POLL_MS;
        if( ( events & CP_SIM_ABSENT ) && sim != SIM_ABSENT )
        {
            u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "SIM: not inserted" );
            sim = SIM_ABSENT;
        }
        if( events & CP_REFRESH )
        {
            if( events & CP_DETACHED )
            {
                lte = nr = 0;
            }
#if ENABLE_U560_NETWORK_5GNET
            if( !radioEnabled )
            {
                radioEnabled = prvCommand( "AT+CFUN=1", 10000U, reply );
            }
#endif
            const char * value;
            int current = prvReadSimState( reply, &value );
            if( current != SIM_UNKNOWN && current != sim )
            {
                u560_log_printf( U560_LOG_MODEM, current == SIM_ABSENT ? U560_LOG_ERROR : U560_LOG_INFO,
                                 "SIM: %s", value );
                sim = current;
            }
            int network = registered;
            if( sim == SIM_READY )
            {
                network = prvNetworkRegistered( reply, &lte, &nr );
            }
            else if( sim != SIM_UNKNOWN )
            {
                lte = nr = network = 0;
            }
#if ENABLE_U560_NETWORK_5GNET
            if( network == 1 && ( registered != 1 || ( events & CP_DETACHED ) ) )
            {
                dialPending = 1;
                lastDial = xTaskGetTickCount() - pdMS_TO_TICKS( CP_POLL_MS );
            }
#endif
            if( network != registered )
            {
                u560_log_printf( U560_LOG_MODEM, registered == 1 && network == 0 ? U560_LOG_ERROR : U560_LOG_INFO,
                                 "Network registered=%d", network );
                registered = network;
#if U560_ENABLE_NETWORK_LED_SAMPLE
                xNetworkRegistered = ( network == 1 );
#endif
            }
        }

        int active = sim == SIM_ABSENT ? 0 : prvPdpActive( reply );
        if( active >= 0 && active != lastActive )
        {
            u560_log_printf( U560_LOG_MODEM, U560_LOG_INFO, "PDP %d %s", PDP_CID,
                             active ? "active" : "inactive" );
            lastActive = active;
        }
#if ENABLE_U560_NETWORK_5GNET
        if( active == 0 || ( events & CP_PDP_DOWN ) )
        {
            if( installed != 0U )
            {
                ( void ) u560_5gnet_apply_addresses( ( installed & U560_5GNET_IPV4 ) ? "" : NULL,
                                                     ( installed & U560_5GNET_IPV6 ) ? "" : NULL );
                installed = 0U;
            }
            attempts = 0U;
        }
        if( active == 0 && sim == SIM_READY && registered == 1 && dialPending &&
            ( TickType_t ) ( xTaskGetTickCount() - lastDial ) >= pdMS_TO_TICKS( CP_POLL_MS ) )
        {
            if( prvActivatePdp( reply ) )
            {
                waitMs = 1000U;
            }
            lastDial = xTaskGetTickCount();
        }
        else if( active == 1 )
        {
            dialPending = 0;
            if( prvCommand( "AT+CGPADDR=1", AT_TIMEOUT_MS, reply ) &&
                prvApplyAddresses( reply, attempts >= 5U, &installed ) )
            {
                attempts = 5U;
            }
            else if( attempts < 20U )
            {
                attempts++;
                waitMs = 1000U;
            }
        }
#endif
        if( xTaskNotifyWait( 0U, UINT32_MAX, &events, pdMS_TO_TICKS( waitMs ) ) != pdTRUE )
        {
            events = waitMs == CP_POLL_MS ? CP_REFRESH : 0U;
        }
    }
}
#endif

void t4mod_product_user_entry(void)
{
#if ENABLE_U560_CONTROL_PLANE
    if( u560_get_factory_mode() > 0 )
    {
        return;
    }

#if U560_ENABLE_NETWORK_LED_SAMPLE
    prvStartLeds();
#endif
#if defined(ENABLE_U560_TPHONE) && (ENABLE_U560_TPHONE == 1)
    tphone_app_start();
#endif
    if( xTaskCreate( prvCpStatusTask, "cp-status", 4096U / sizeof( StackType_t ), NULL, 3U, NULL ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start CP status task" );
    }
#endif
}
