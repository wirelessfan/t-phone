set(PORT_DIR ${FREERTOS_KERNEL_DIR}/portable/GCC/ARM_CA7)
set(CMSIS_AR_INCLUDE_DIR ${REPO_ROOT}/Platform/Driver/CMSIS/Core_AR/Include)
set(U560_DEVICE_INCLUDE_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/inc)
set(U560_COMMON_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/common)
set(U560_GPIO_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/gpio)
set(U560_IPC_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/ipc)
set(U560_IPC_INCLUDE_DIR ${U560_IPC_DIR}/inc)
set(VIRTIO_DRIVER_DIR ${REPO_ROOT}/Platform/Driver/virtio)
set(U560_NETIF_DIR ${REPO_ROOT}/Platform/Network/netif)
set(FREERTOS_PLUS_CLI_DIR ${REPO_ROOT}/Platform/Os/FreeRTOS-Plus/Source/FreeRTOS-Plus-CLI)
set(LFS_DIR ${REPO_ROOT}/Platform/ThirdParty/lfs)
set(LFS_PORT_DIR ${REPO_ROOT}/Platform/Components/bw_lfs/port)
set(U560_SPI_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/spi)
set(U560_PWR_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/pwr)
set(U560_RTC_DIR ${REPO_ROOT}/Platform/Driver/Device/U560/rtc)
include(${REPO_ROOT}/Platform/Components/bw_at_broker/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_mdm_chan/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_cmi/component.cmake)
if(U560_ENABLE_UART_AT)
    include(${REPO_ROOT}/Platform/Components/bw_uart_at/component.cmake)
endif()
include(${REPO_ROOT}/Platform/Components/bw_usb/component.cmake)
include(${REPO_ROOT}/Platform/ThirdParty/mbedtls/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_memory/component.cmake)
if(U560_ENABLE_OTA)
    include(${REPO_ROOT}/Platform/Components/bw_ota/component.cmake)
endif()
if(U560_ENABLE_HTTP)
    include(${REPO_ROOT}/Platform/Components/bw_http/component.cmake)
    add_dependencies(${PROJECT_NAME}.elf bw_http_generate_ca)
endif()
include(${REPO_ROOT}/Platform/Components/bw_network_services/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_runtime/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_sys_monitor/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_diag/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_cli/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_cp_services/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_power/component.cmake)
include(${REPO_ROOT}/Platform/Components/bw_tphone/component.cmake)

set(FREERTOS_CONFIG_DIR
    ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry
    ${BW_DIAG_INCLUDE_DIRS}
)
set(FREERTOS_PORT_DIR ${PORT_DIR})
set(PROJECT_ROOT_DIR ${CMAKE_CURRENT_SOURCE_DIR})
add_subdirectory(${U560_MBEDTLS_PORT_DIR} ${CMAKE_CURRENT_BINARY_DIR}/mbedtls-build)
add_subdirectory(${REPO_ROOT}/Platform/Network/lwip ${CMAKE_CURRENT_BINARY_DIR}/lwip-build)

target_sources(${PROJECT_NAME}.elf PRIVATE
    ${PORT_DIR}/port.c
    ${PORT_DIR}/portASM.s
    ${CMAKE_CURRENT_SOURCE_DIR}/common/bsp/bsp_uart.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/bsp/bsp_gic.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/bsp/bsp_mmu.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/bsp/bsp_cache.c
    ${FREERTOS_PLUS_CLI_DIR}/FreeRTOS_CLI.c
    ${BW_CLI_SOURCES}
    ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry/ap_version.c
    ${BW_SYS_MONITOR_SOURCES}
    ${BW_OTA_SOURCES}
    ${U560_NETIF_DIR}/net_config.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry/main.c
    ${U560_NETIF_DIR}/u560_netif.c
    ${U560_COMMON_DIR}/common.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry/cstartup.s
    ${U560_GPIO_DIR}/src/gpio_pad.c
    ${U560_GPIO_DIR}/src/key.c
    ${REPO_ROOT}/Platform/Network/lwip/port/lwip_ping.c
    ${REPO_ROOT}/Platform/Network/lwip/port/lwip_nat.c
    ${REPO_ROOT}/Platform/Network/lwip/port/u560_fast_nat.c
    ${REPO_ROOT}/Platform/Network/lwip/port/u560_fast_nat_tx.c
    ${REPO_ROOT}/Platform/Driver/Device/U560/clk/src/dw_clk.c
    ${REPO_ROOT}/Platform/Driver/CMSIS/Core_AR/Source/cr8_cache/arm_cache.c
    # LittleFS
    ${LFS_PORT_DIR}/nor_lfs_port.c
    ${LFS_DIR}/lfs.c
    ${LFS_DIR}/lfs_util.c
    ${U560_SPI_DIR}/src/spi.c
    ${U560_SPI_DIR}/src/dw_spi.c
    ${U560_SPI_DIR}/src/dw_spi_dev.c
    ${U560_SPI_DIR}/src/dw_spi_xfer.c
    ${U560_SPI_DIR}/src/spi_nor_flash.c
    ${U560_PWR_DIR}/src/soc_reset.c
    # RTC driver
    ${U560_RTC_DIR}/src/rtc.c
    # CMSIS GIC interrupt controller (provides IRQ_Enable / IRQ_Disable)
    ${CMAKE_CURRENT_SOURCE_DIR}/common/bsp/irq_ctrl_adapter.c
    ${BW_MEMORY_SOURCES}
    ${BW_NETWORK_SERVICES_SOURCES}
    ${U560_RUNTIME_SOURCES}
    ${BW_DIAG_SOURCES}
    ${U560_IPC_DIR}/src/u560_cpcomm.c
    ${BW_POWER_SOURCES}
    ${U560_IPC_DIR}/src/ap2syscore_comm.c
    ${U560_IPC_DIR}/src/u560_vserial.c
    ${U560_IPC_DIR}/src/u560_cp_rx.c
    ${BW_CP_SERVICES_SOURCES}
    ${U560_AT_BROKER_SOURCES}
    ${BW_MDM_CHAN_SOURCES}
    ${BW_CMI_SOURCES}
    ${BW_UART_AT_SOURCES}
    ${VIRTIO_DRIVER_DIR}/virtio_amp.c
    ${VIRTIO_DRIVER_DIR}/virtio_mmio.c
    ${VIRTIO_DRIVER_DIR}/virtio_net.c
    ${VIRTIO_DRIVER_DIR}/virtio_transport.c
    ${VIRTIO_DRIVER_DIR}/virtqueue.c
    ${VIRTIO_DRIVER_DIR}/virtio_amp_ctrl.c
    ${VIRTIO_DRIVER_DIR}/u560_apdiag_bridge.c
    ${REPO_ROOT}/Platform/Network/lwip/port/virtio_netif.c
    ${U560_USB_SOURCES}
    ${U560_USB_DRIVER_SOURCES}
    ${BW_HTTP_SOURCES}
    ${T4MOD_PRODUCT_SOURCES}
)

if(U560_ENABLE_TPHONE)
    target_sources(${PROJECT_NAME}.elf PRIVATE ${BW_TPHONE_SOURCES})
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE
        ENABLE_U560_TPHONE=1
        LV_CONF_INCLUDE_SIMPLE=1
    )
    target_link_libraries(${PROJECT_NAME}.elf PRIVATE bw_lvgl bw_spim)
else()
    target_compile_definitions(${PROJECT_NAME}.elf PRIVATE ENABLE_U560_TPHONE=0)
endif()

if(U560_ENABLE_OTA_HTTP)
    target_sources(${PROJECT_NAME}.elf PRIVATE ${BW_OTA_HTTP_SOURCES})
endif()

if(U560_ENABLE_ETHERNET)
    target_sources(${PROJECT_NAME}.elf PRIVATE
        ${U560_NETIF_DIR}/u560_eth_netif.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/eth/src/dw_eth_qos.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/eth/src/drv_eth_phy.c
    )
endif()

if(U560_ENABLE_LCD)
    target_sources(${PROJECT_NAME}.elf PRIVATE
        ${U560_SPI_DIR}/src/spi_lcd.c
    )
endif()
if(U560_ENABLE_SDIO)
    target_sources(${PROJECT_NAME}.elf PRIVATE
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_dev.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_init.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_host.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_options.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_dev_config.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_card.c
        ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/src/sdio_prof_light.c
    )
endif()

target_include_directories(${PROJECT_NAME}.elf PRIVATE
    ${REPO_ROOT}/Platform/interface/include
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry
    ${U560_NETIF_DIR}
    ${BW_CP_SERVICES_INCLUDE_DIRS}
    ${BW_POWER_INCLUDE_DIRS}
    ${CMAKE_CURRENT_SOURCE_DIR}/common/bsp
    ${U560_GEN_DIR}
    ${FREERTOS_PLUS_CLI_DIR}
    ${CMSIS_AR_INCLUDE_DIR}
    ${U560_DEVICE_INCLUDE_DIR}
    ${BW_SYS_MONITOR_INCLUDE_DIRS}
    ${U560_COMMON_DIR}
    ${U560_GPIO_DIR}/inc
    ${U560_IPC_INCLUDE_DIR}
    ${U560_AT_BROKER_INCLUDE_DIRS}
    ${BW_MDM_CHAN_INCLUDE_DIRS}
    ${BW_CMI_INCLUDE_DIRS}
    ${BW_UART_AT_INCLUDE_DIRS}
    ${BW_MEMORY_INCLUDE_DIRS}
    ${BW_OTA_INCLUDE_DIRS}
    ${BW_HTTP_INCLUDE_DIRS}
    ${BW_NETWORK_SERVICES_INCLUDE_DIRS}
    ${U560_RUNTIME_INCLUDE_DIRS}
    ${BW_DIAG_INCLUDE_DIRS}
    ${BW_CLI_INCLUDE_DIRS}
    ${REPO_ROOT}/Platform/ThirdParty/mbedtls/include
    ${U560_USB_INCLUDE_DIRS}
    ${U560_USB_DRIVER_INCLUDE_DIRS}
    ${VIRTIO_DRIVER_DIR}
    ${FREERTOS_KERNEL_INCLUDES}
    ${PORT_DIR}
    ${REPO_ROOT}/Platform/Driver/Device/U560
    ${U560_SPI_DIR}/inc
    ${REPO_ROOT}/Platform/Driver/Device/U560/eth/inc
    ${REPO_ROOT}/Platform/Driver/Device/U560/sdio/inc
    ${REPO_ROOT}/Platform/Driver/Device/U560/clk/inc
    ${U560_PWR_DIR}/inc
    ${LWIP_INCLUDE_DIRS}
    ${REPO_ROOT}/Platform/Network/lwip/lwip-2.1.2/src/include/lwip
    ${REPO_ROOT}/Platform/Network/lwip/port/include
    ${REPO_ROOT}/Platform/Network/nat/inc
    ${LFS_DIR}
    ${LFS_PORT_DIR}
    ${REPO_ROOT}/recovery/include
    ${U560_RTC_DIR}/inc
    ${BW_TPHONE_INCLUDE_DIRS}
    ${T4MOD_PRODUCT_INCLUDE_DIRS}
)

set_source_files_properties(
    ${REPO_ROOT}/Platform/Components/bw_cli/src/cli_app.c
    ${REPO_ROOT}/Platform/Components/bw_diag/src/crash_diag.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry/main.c
    ${REPO_ROOT}/Platform/Components/bw_runtime/src/system.c
    PROPERTIES COMPILE_OPTIONS "-fno-omit-frame-pointer;-fno-optimize-sibling-calls"
)
set_source_files_properties(${REPO_ROOT}/Platform/Components/bw_memory/src/u560_memcpy.c PROPERTIES
    COMPILE_OPTIONS "-O3;-fno-tree-vectorize"
)
