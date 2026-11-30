# lwIP 2.1.2 TCP/IP Stack CMake Configuration

# Check if lwIP source directory exists
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/lwip-2.1.2/src")
    message(WARNING "lwIP source not found at ${CMAKE_CURRENT_SOURCE_DIR}/lwip-2.1.2/")
    message(WARNING "Please run download_lwip.bat to download lwIP 2.1.2 source code")
    message(WARNING "lwIP will be excluded from the build")
    return()
endif()

message(STATUS "Configuring lwIP 2.1.2 TCP/IP stack")

# lwIP source directories
set(LWIP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/lwip-2.1.2)
set(LWIP_SRC_DIR ${LWIP_DIR}/src)
set(LWIP_PORT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/port)

# lwIP core source files
set(LWIP_CORE_SOURCES
    # Core IPv4
    ${LWIP_SRC_DIR}/core/init.c
    ${LWIP_SRC_DIR}/core/def.c
    ${LWIP_SRC_DIR}/core/dns.c
    ${LWIP_SRC_DIR}/core/inet_chksum.c
    ${LWIP_SRC_DIR}/core/ip.c
    ${LWIP_SRC_DIR}/core/mem.c
    ${LWIP_SRC_DIR}/core/memp.c
    ${LWIP_SRC_DIR}/core/netif.c
    ${LWIP_SRC_DIR}/core/pbuf.c
    ${LWIP_SRC_DIR}/core/raw.c
    ${LWIP_SRC_DIR}/core/stats.c
    ${LWIP_SRC_DIR}/core/sys.c
    ${LWIP_SRC_DIR}/core/altcp.c
    ${LWIP_SRC_DIR}/core/altcp_alloc.c
    ${LWIP_SRC_DIR}/core/altcp_tcp.c
    ${LWIP_SRC_DIR}/core/tcp.c
    ${LWIP_SRC_DIR}/core/tcp_in.c
    ${LWIP_SRC_DIR}/core/tcp_out.c
    ${LWIP_SRC_DIR}/core/timeouts.c
    ${LWIP_SRC_DIR}/core/udp.c
    
    # IPv4
    ${LWIP_SRC_DIR}/core/ipv4/autoip.c
    ${LWIP_SRC_DIR}/core/ipv4/dhcp.c
    ${LWIP_SRC_DIR}/core/ipv4/etharp.c
    ${LWIP_SRC_DIR}/core/ipv4/icmp.c
    ${LWIP_SRC_DIR}/core/ipv4/igmp.c
    ${LWIP_SRC_DIR}/core/ipv4/ip4_frag.c
    ${LWIP_SRC_DIR}/core/ipv4/ip4.c
    ${LWIP_SRC_DIR}/core/ipv4/ip4_addr.c

    # IPv6
    ${LWIP_SRC_DIR}/core/ipv6/dhcp6.c
    ${LWIP_SRC_DIR}/core/ipv6/ethip6.c
    ${LWIP_SRC_DIR}/core/ipv6/icmp6.c
    ${LWIP_SRC_DIR}/core/ipv6/inet6.c
    ${LWIP_SRC_DIR}/core/ipv6/ip6.c
    ${LWIP_SRC_DIR}/core/ipv6/ip6_addr.c
    ${LWIP_SRC_DIR}/core/ipv6/ip6_frag.c
    ${LWIP_SRC_DIR}/core/ipv6/mld6.c
    ${LWIP_SRC_DIR}/core/ipv6/nd6.c
)

# lwIP API source files
set(LWIP_API_SOURCES
    ${LWIP_SRC_DIR}/api/api_lib.c
    ${LWIP_SRC_DIR}/api/api_msg.c
    ${LWIP_SRC_DIR}/api/err.c
    ${LWIP_SRC_DIR}/api/if_api.c
    ${LWIP_SRC_DIR}/api/netbuf.c
    ${LWIP_SRC_DIR}/api/netdb.c
    ${LWIP_SRC_DIR}/api/netifapi.c
    ${LWIP_SRC_DIR}/api/sockets.c
    ${LWIP_SRC_DIR}/api/tcpip.c
)

# lwIP network interface source files
set(LWIP_NETIF_SOURCES
    ${LWIP_SRC_DIR}/netif/ethernet.c
    ${LWIP_SRC_DIR}/netif/bridgeif.c
    ${LWIP_SRC_DIR}/netif/slipif.c
    ${LWIP_SRC_DIR}/netif/bridgeif_fdb.c
)

# lwIP application source files
set(LWIP_APP_SOURCES
    ${LWIP_SRC_DIR}/apps/lwiperf/lwiperf.c
    ${LWIP_SRC_DIR}/apps/sntp/sntp.c
)

# FreeRTOS port source files (to be implemented)
set(LWIP_PORT_SOURCES
    ${LWIP_PORT_DIR}/sys_arch.c  # Minimal implementation - full version in task 2.2
    ${LWIP_PORT_DIR}/u560_client_traffic.c
    ${LWIP_PORT_DIR}/u560_client_traffic_lwip.c
)

# NAT (Network Address Translation) source files
set(NAT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../nat)
set(NAT_SRC_DIR ${NAT_DIR}/src)
set(NAT_INC_DIR ${NAT_DIR}/inc)

list(APPEND NAT_SOURCES
    ${NAT_SRC_DIR}/nat.c
    ${NAT_SRC_DIR}/nat_firewall.c
    ${NAT_SRC_DIR}/nat_bitmap.c
    ${NAT_SRC_DIR}/net_chksum.c
    ${NAT_SRC_DIR}/ipv4_nat.c
    ${NAT_SRC_DIR}/ipv4_nat_entry.c
    ${NAT_SRC_DIR}/ipv6_nat.c
    ${NAT_SRC_DIR}/ipv6_nat_entry.c
)

# Create lwIP library target
add_library(lwip STATIC
    ${LWIP_CORE_SOURCES}
    ${LWIP_API_SOURCES}
    ${LWIP_NETIF_SOURCES}
    ${LWIP_APP_SOURCES}
    ${LWIP_PORT_SOURCES}
    ${NAT_SOURCES}
)

# lwIP include directories
target_include_directories(lwip PUBLIC
    ${LWIP_SRC_DIR}/include
    ${LWIP_SRC_DIR}/include/lwip
    ${LWIP_PORT_DIR}/include
    ${FREERTOS_KERNEL_INCLUDES}  # Required for port layer headers
)

# Add FreeRTOSConfig.h directory if provided by parent project
if(DEFINED FREERTOS_CONFIG_DIR)
    target_include_directories(lwip PUBLIC ${FREERTOS_CONFIG_DIR})
endif()

# Add project root directory if provided (for project-specific headers like v2p_ca9_system.h)
if(DEFINED PROJECT_ROOT_DIR)
    target_include_directories(lwip PUBLIC ${PROJECT_ROOT_DIR})
endif()

if(DEFINED LWIP_EXTRA_INCLUDE_DIRS)
    target_include_directories(lwip PUBLIC ${LWIP_EXTRA_INCLUDE_DIRS})
endif()

# Add FreeRTOS port directory if provided (for portmacro.h)
if(DEFINED FREERTOS_PORT_DIR)
    target_include_directories(lwip PUBLIC ${FREERTOS_PORT_DIR})
endif()

if(DEFINED CMSIS_AR_INCLUDE_DIR)
    target_include_directories(lwip PUBLIC ${CMSIS_AR_INCLUDE_DIR})
endif()

if(DEFINED NAT_DIR)
    target_include_directories(lwip PUBLIC 
        ${NAT_INC_DIR}
        ${U560_RTC_DIR}/inc
)
endif()

# lwIP compile definitions
target_compile_definitions(lwip PUBLIC
    LWIP_DEBUG=1
    CONFIG_NET_NAT=1
    CONFIG_NET_NAT_HASH=1
)

# Compiler options for lwIP
target_compile_options(lwip PRIVATE
    -Wall
    -Wno-unused-parameter
    -Wno-unused-variable
    -Wno-error=int-conversion
    -Wno-error=incompatible-pointer-types
    -Wno-error=implicit-function-declaration
)

# Export lwIP variables for use in other CMakeLists
set(LWIP_INCLUDE_DIRS
    ${LWIP_SRC_DIR}/include
    ${LWIP_PORT_DIR}/include
    PARENT_SCOPE
)

set(LWIP_LIBRARY lwip PARENT_SCOPE)

message(STATUS "lwIP configuration complete")
message(STATUS "  Source dir: ${LWIP_SRC_DIR}")
message(STATUS "  Port dir: ${LWIP_PORT_DIR}")
