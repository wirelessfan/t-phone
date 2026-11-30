#include "u560_mod.h"
#include "FreeRTOS.h"
#include "task.h"
#include "u560_5gnet.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include <limits.h>
#include <stdio.h>

int u560_net_get_session( u560_net_session_t * session )
{
    u560_5gnet_pdp_t pdp;

    if( session == NULL )
    {
        return -1;
    }
    *session = ( u560_net_session_t ) { 0 };
    if( u560_5gnet_get_pdp( &pdp ) != 0 )
    {
        return -1;
    }
    session->cid = pdp.cid;
    session->generation = pdp.generation;
    if( pdp.ipv4_ready )
    {
        ipaddr_ntoa_r( &pdp.ipv4, session->ipv4, sizeof( session->ipv4 ) );
    }
    if( pdp.ipv6_ready )
    {
        ipaddr_ntoa_r( &pdp.ipv6, session->ipv6, sizeof( session->ipv6 ) );
    }
    return 0;
}

int u560_task_start( const char * name, void (*entry)(void *), void * arg,
                     uint32_t stack_bytes, unsigned int priority )
{
    uint32_t words = stack_bytes / sizeof( StackType_t );
    if( ( stack_bytes % sizeof( StackType_t ) ) != 0U )
    {
        words++;
    }
    if( ( name == NULL ) || ( entry == NULL ) || ( priority >= configMAX_PRIORITIES ) ||
        ( words < configMINIMAL_STACK_SIZE ) || ( ( configSTACK_DEPTH_TYPE ) words != words ) )
    {
        return -1;
    }
    return ( xTaskCreate( entry, name, words, arg, priority, NULL ) == pdPASS ) ? 0 : -1;
}

void u560_task_sleep( uint32_t milliseconds )
{
    uint64_t ticks = ( ( uint64_t ) milliseconds * configTICK_RATE_HZ + 999U ) / 1000U;
    vTaskDelay( ( TickType_t ) ( ( ticks > portMAX_DELAY ) ? portMAX_DELAY : ticks ) );
}

void u560_task_exit( void )
{
    vTaskDelete( NULL );
}

int u560_socket_open( u560_socket_type_t type, const char * host, uint16_t port,
                      uint32_t io_timeout_ms )
{
    struct addrinfo hints = { 0 };
    struct addrinfo * addresses;
    struct addrinfo * address;
    int timeout;
    char service[6];
    int fd = -1;

    if( ( host == NULL ) || ( host[0] == '\0' ) || ( port == 0U ) ||
        ( io_timeout_ms > INT_MAX ) || ( ( type != U560_SOCKET_TCP ) && ( type != U560_SOCKET_UDP ) ) )
    {
        return -1;
    }
    hints.ai_socktype = ( type == U560_SOCKET_TCP ) ? SOCK_STREAM : SOCK_DGRAM;
    snprintf( service, sizeof( service ), "%u", ( unsigned int ) port );
    if( lwip_getaddrinfo( host, service, &hints, &addresses ) != 0 )
    {
        return -1;
    }
    /* The SDK configures lwIP socket timeouts as integer milliseconds. */
    timeout = ( int ) io_timeout_ms;
    for( address = addresses; address != NULL; address = address->ai_next )
    {
        fd = lwip_socket( address->ai_family, hints.ai_socktype, 0 );
        if( fd < 0 )
        {
            continue;
        }
        if( ( lwip_setsockopt( fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof( timeout ) ) == 0 ) &&
            ( lwip_setsockopt( fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof( timeout ) ) == 0 ) &&
            ( lwip_connect( fd, address->ai_addr, address->ai_addrlen ) == 0 ) )
        {
            break;
        }
        lwip_close( fd );
        fd = -1;
    }
    lwip_freeaddrinfo( addresses );
    return fd;
}

int u560_socket_send( int fd, const void * data, size_t size )
{
    if( ( data == NULL ) || ( size > INT_MAX ) )
    {
        return -1;
    }
    return lwip_send( fd, data, size, 0 );
}

int u560_socket_receive( int fd, void * data, size_t size )
{
    if( ( data == NULL ) || ( size > INT_MAX ) )
    {
        return -1;
    }
    return lwip_recv( fd, data, size, 0 );
}

int u560_socket_close( int fd )
{
    return lwip_close( fd );
}
