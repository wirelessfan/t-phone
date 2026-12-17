cmake_minimum_required(VERSION 3.18)

project(u560_p1 C ASM)

set(CMAKE_C_STANDARD 99)

set(PRODUCT "evbv1p3_mod" CACHE STRING "t4mod product directory name")
set(T4MOD_MODEL "t4modv4" CACHE STRING "Module hardware model")
if(NOT T4MOD_MODEL MATCHES "^t4modv[24]$")
    message(FATAL_ERROR "Unsupported t4mod model: ${T4MOD_MODEL}")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/${PRODUCT}/lib/config.cmake" OPTIONAL)

option(U560_ENABLE_SDIO "Build SDIO host" OFF)
option(U560_ENABLE_ETHERNET "Build Ethernet driver and netif" OFF)
option(U560_ENABLE_LCD "Build SPI LCD driver" OFF)

option(U560_ENABLE_CLI "Start the FreeRTOS CLI on UART3 and AP Diag" ON)
option(U560_ENABLE_USB "Initialize the AP USB composite device" ON)
option(U560_ENABLE_CONTROL_PLANE "Enable modem AT and CP monitoring" ON)
option(U560_ENABLE_UART_AT "Handle USB AT and DIAG AT commands" ON)
option(U560_NETWORK_5GNET "Start the cellular virtio-net interface" ON)
option(U560_ENABLE_NETWORK_LED_SAMPLE "Show SIM, registration and TX/RX activity on the EVB LEDs" ON)
option(U560_ENABLE_AMP "Enable the AMP control channel" ON)
option(U560_MDM_CHAN_TAF_REFERENCE "Enable optional CMI/TAF reference binding" OFF)
if(U560_MDM_CHAN_TAF_REFERENCE AND NOT U560_ENABLE_CONTROL_PLANE)
    message(FATAL_ERROR "The optional TAF reference requires CONTROL_PLANE")
endif()
option(U560_ENABLE_SLEEP "Enable AP low-power idle" ON)
option(U560_ENABLE_OTA "Build the AP OTA component" OFF)
option(U560_ENABLE_HTTP "Build the AP HTTP client" OFF)
option(U560_ENABLE_OTA_HTTP "Enable the HTTP OTA client" OFF)
option(U560_ENABLE_AP_CRASH_STORE "Persist AP crash reports to LittleFS" ON)
option(CONFIG_ETH_POLLING_EN "Poll the optional Ethernet PHY for link changes" ON)
option(U560_VIRTIO_INIT_LOG "Log virtio initialization" OFF)
option(U560_NET_PATH_DIAG_ENABLE "Collect network path timing counters" OFF)
option(U560_FAST_NAT_DEFAULT_ENABLE "Enable fast NAT at startup" ON)
option(U560_FAST_NAT_FORWARD_ENABLE "Enable fast NAT direct forwarding" ON)
option(U560_USB_RNDIS_TX_LATE_SEAL_ENABLE "Append frames to a pending RNDIS TX aggregate" ON)
option(U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE "Reserve RNDIS TX queue entries for TCP ACKs" ON)
option(U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE "Coalesce superseded TCP ACKs on USB TX" ON)
option(U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE "Publish RNDIS TX packets in batches" ON)
option(U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE "Notify CP once per RNDIS RX aggregate" ON)
option(U560_ENABLE_LIGHT_SLEEP_CLOCK_GATING "Program AP light-sleep clock gates" ON)
option(U560_ENABLE_LIGHT_SLEEP_CM3 "Request CM3 light sleep by default" OFF)
option(U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP "Use a board-validated continuous counter across light sleep" OFF)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
include("${CMAKE_CURRENT_SOURCE_DIR}/${PRODUCT}/product.cmake")
if(NOT U560_ENABLE_USB OR NOT U560_ENABLE_CONTROL_PLANE)
    set(U560_ENABLE_UART_AT OFF)
endif()
if(NOT U560_ENABLE_OTA OR NOT U560_ENABLE_HTTP)
    set(U560_ENABLE_OTA_HTTP OFF)
endif()
list(REMOVE_ITEM T4MOD_PRODUCT_SOURCES ${T4MOD_PRODUCT_USER_ENTRY} ${T4MOD_PRODUCT_APP_SOURCES})
message(STATUS "Building module: ${PRODUCT} / ${T4MOD_MODEL}")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(RTOS_PYTHON "${Python3_EXECUTABLE}")
include(${REPO_ROOT}/CMake/rtos_common.cmake)
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-fmacro-prefix-map=${REPO_ROOT}/=>")

add_executable(${PROJECT_NAME}.elf ${FREERTOS_KERNEL_SOURCES})
# Shared USB buffer layout and trace settings also apply to dependent libraries.
add_compile_definitions(
    U560_ENABLE_NETWORK_LED_SAMPLE=$<BOOL:${U560_ENABLE_NETWORK_LED_SAMPLE}>
    ENABLE_U560_USB=$<BOOL:${U560_ENABLE_USB}>
    ENABLE_U560_CONTROL_PLANE=$<BOOL:${U560_ENABLE_CONTROL_PLANE}>
    ENABLE_U560_MDM_CHAN_TAF_REFERENCE=$<BOOL:${U560_MDM_CHAN_TAF_REFERENCE}>
    ENABLE_U560_UART_AT=$<BOOL:${U560_ENABLE_UART_AT}>
    ENABLE_U560_NETWORK_5GNET=$<BOOL:${U560_NETWORK_5GNET}>
    ENABLE_U560_AMP=$<BOOL:${U560_ENABLE_AMP}>
    ENABLE_U560_SLEEP=$<BOOL:${U560_ENABLE_SLEEP}>
    ENABLE_U560_OTA_HTTP=$<BOOL:${U560_ENABLE_OTA_HTTP}>
    ENABLE_U560_AP_CRASH_STORE=$<BOOL:${U560_ENABLE_AP_CRASH_STORE}>
    U560_CP_MAINBUF_EXT_ENABLE=$<BOOL:${U560_ENABLE_AMP}>
    U560_USB_RNDIS_TX_SG_ENABLE=1
    U560_USB_RNDIS_RX_AGGR_14K_ENABLE=1
    U560_USB_RNDIS_TX_LATE_SEAL_ENABLE=$<BOOL:${U560_USB_RNDIS_TX_LATE_SEAL_ENABLE}>
    U560_USB_RNDIS_TX_SG_DESC_COUNT=64
    U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE=$<BOOL:${U560_USB_RNDIS_TX_ACK_QUEUE_ENABLE}>
    U560_NET_PATH_DIAG_ENABLE=$<BOOL:${U560_NET_PATH_DIAG_ENABLE}>
)

target_compile_definitions(${PROJECT_NAME}.elf PRIVATE
    ROLE_AP=1
    ENABLE_U560_CLI=$<BOOL:${U560_ENABLE_CLI}>
    LFS_THREADSAFE
    ENABLE_U560_LIGHT_SLEEP_CLOCK_GATING=$<BOOL:${U560_ENABLE_LIGHT_SLEEP_CLOCK_GATING}>
    ENABLE_U560_LIGHT_SLEEP_CM3=$<BOOL:${U560_ENABLE_LIGHT_SLEEP_CM3}>
    U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP=$<BOOL:${U560_ARCH_COUNTER_CONTINUOUS_IN_LIGHT_SLEEP}>
    ENABLE_U560_ETHERNET=$<BOOL:${U560_ENABLE_ETHERNET}>
    CONFIG_ETH_POLLING_EN=$<BOOL:${CONFIG_ETH_POLLING_EN}>
    ENABLE_U560_WIFI=0
    ENABLE_U560_LVGL=0
    ENABLE_U560_CP_STATE_MONITOR=0
    ENABLE_U560_POWEROFF_CHARGE=0
    U560_MBEDTLS_PROFILE_FULL=0
    U560_MBEDTLS_TLS_CLIENT_ENABLE=1
    U560_MBEDTLS_SHA256_ENABLE=1
    CONFIG_VIRTIO_ENABLE_AMP=$<BOOL:${U560_NETWORK_5GNET}>
    VIRTIO_INIT_LOG_ENABLE=$<BOOL:${U560_VIRTIO_INIT_LOG}>
    CONFIG_SDIO_PROFILE=2
    U560_USB_FORCE_INIT_IGNORE_AP_USEUSB=0
    U560_USB_RNDIS_RX_ZEROCOPY_ENABLE=0
    U560_USB_RNDIS_RX_ZEROCOPY_TRACE_ENABLE=0
    U560_USB_RNDIS_RX_AGGR_PERF_ENABLE=1
    U560_USB_RNDIS_TX_AGGR_ENABLE=1
    U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE=$<BOOL:${U560_USB_RNDIS_TX_BATCH_PUBLISH_ENABLE}>
    U560_USB_RNDIS_TX_BATCH_WAIT_MS=1
    U560_USB_RNDIS_TX_PBUF_QUEUE_LEN=256
    U560_USB_RNDIS_TX_SG_BATCH_MAX=128
    U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE=$<BOOL:${U560_USB_RNDIS_RX_CP_BATCH_KICK_ENABLE}>
    U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE=$<BOOL:${U560_USB_RNDIS_TX_ACK_COALESCE_ENABLE}>
    U560_FAST_NAT_DEFAULT_ENABLE=$<BOOL:${U560_FAST_NAT_DEFAULT_ENABLE}>
    U560_FAST_NAT_FORWARD_ENABLE=$<BOOL:${U560_FAST_NAT_FORWARD_ENABLE}>
    U560_LFS_STORAGE_NOR=1
    U560_LFS_CUSTOM_ALLOC=1
    U560_CA7=1
    CONFIG_PLATFORM_CHIP=1
    U560_USB_DEFAULT_STATE=USB_DEVICE_MODE_RUNTIME
    U560_USB_PROFILE=U560_USB_PROFILE_FULL
    U560_USB_NET_MODE=0
    U560_USB_RNDIS_MODE=0
)

if(U560_ENABLE_ETHERNET)
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE
        ETH_ENABLE=1
        USE_HAL_ETH_REGISTER_CALLBACKS=1
    )
endif()

include(cmake/platform.cmake)
include(cmake/image.cmake)
include(cmake/components.cmake)

rtos_add_common_lib(${PROJECT_NAME}.elf)
target_link_libraries(${PROJECT_NAME}.elf PRIVATE
    ${LWIP_LIBRARY} ${U560_MBEDTLS_TARGET} ${T4MOD_PRODUCT_LINK_LIBRARIES} m
)

set(mod_interface ${REPO_ROOT}/Platform/interface)
add_library(u560_interface STATIC
    ${mod_interface}/src/u560_mod.c
    ${mod_interface}/src/u560_log.c
    ${mod_interface}/src/u560_drivers.c)
foreach(prop INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS)
    get_target_property(value ${PROJECT_NAME}.elf ${prop})
    if(value)
        set_property(TARGET u560_interface PROPERTY ${prop} "${value}")
    endif()
endforeach()
target_include_directories(u560_interface PUBLIC ${mod_interface}/include ${BW_HTTP_INCLUDE_DIRS})
target_compile_definitions(u560_interface PUBLIC
    ENABLE_U560_OTA=$<BOOL:${U560_ENABLE_OTA}>
    ENABLE_U560_HTTP=$<BOOL:${U560_ENABLE_HTTP}>)
target_compile_definitions(u560_interface PRIVATE
    U560_MOD_SDIO=$<BOOL:${U560_ENABLE_SDIO}>
    U560_MOD_LCD=$<BOOL:${U560_ENABLE_LCD}>)
add_library(u560_vendor_app OBJECT ${T4MOD_PRODUCT_USER_ENTRY} ${T4MOD_PRODUCT_APP_SOURCES})
target_link_libraries(u560_vendor_app PRIVATE u560_interface)
target_include_directories(u560_vendor_app PRIVATE
    ${FREERTOS_KERNEL_INCLUDES} ${FREERTOS_CONFIG_DIR} ${PORT_DIR}
    ${BW_NETWORK_SERVICES_INCLUDE_DIRS}
    ${BW_CMI_INCLUDE_DIRS}
    ${BW_TPHONE_INCLUDE_DIRS})
target_compile_definitions(u560_vendor_app PRIVATE
    ENABLE_U560_TPHONE=$<BOOL:${U560_ENABLE_TPHONE}>)
target_sources(${PROJECT_NAME}.elf PRIVATE $<TARGET_OBJECTS:u560_vendor_app>)
target_link_libraries(${PROJECT_NAME}.elf PRIVATE u560_interface)
include(${REPO_ROOT}/CMake/sdk_private.cmake)
u560_sdk_private_libraries("${CMAKE_CURRENT_SOURCE_DIR}")
