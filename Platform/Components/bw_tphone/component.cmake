option(U560_ENABLE_TPHONE "Enable T-Phone LVGL UI and QEMU virtual panel" ON)

set(BW_TPHONE_LVGL_DIR "${REPO_ROOT}/Platform/ThirdParty/lvgl-8.3.11")
set(BW_TPHONE_SPIM_DIR "${REPO_ROOT}/Platform/ThirdParty/spim")
set(BW_TPHONE_CONFIG_DIR "${CMAKE_CURRENT_LIST_DIR}/config")

set(BW_TPHONE_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/fwp_panel_drv.c
    ${CMAKE_CURRENT_LIST_DIR}/src/tphone_lvgl_port.c
    ${CMAKE_CURRENT_LIST_DIR}/src/tphone_cli.c
    ${CMAKE_CURRENT_LIST_DIR}/framework/tphone_eventbus.c
    ${CMAKE_CURRENT_LIST_DIR}/framework/tphone_page_mgr.c
    ${CMAKE_CURRENT_LIST_DIR}/services/bw_tphone_store.c
    ${CMAKE_CURRENT_LIST_DIR}/services/bw_pb_service.c
    ${CMAKE_CURRENT_LIST_DIR}/services/bw_cl_service.c
    ${CMAKE_CURRENT_LIST_DIR}/services/bw_sms_service.c
    ${CMAKE_CURRENT_LIST_DIR}/services/bw_call_service.c
    ${CMAKE_CURRENT_LIST_DIR}/services/bw_modem_if.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/bw_font_gb2312_16.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/tphone_ime.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/tphone_ui_shell.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_idle.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_dialer.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_incall.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_menu.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_pb.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_cl.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_sms.c
    ${CMAKE_CURRENT_LIST_DIR}/ui/page_settings.c
)

set(BW_TPHONE_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
    ${CMAKE_CURRENT_LIST_DIR}/framework
    ${CMAKE_CURRENT_LIST_DIR}/services
    ${CMAKE_CURRENT_LIST_DIR}/ui
    ${BW_TPHONE_CONFIG_DIR}
    ${BW_TPHONE_LVGL_DIR}
    ${BW_TPHONE_SPIM_DIR}/include
)

if(U560_ENABLE_TPHONE)
    file(GLOB_RECURSE BW_LVGL_CORE_SOURCES "${BW_TPHONE_LVGL_DIR}/src/*.c")
    add_library(bw_lvgl STATIC ${BW_LVGL_CORE_SOURCES})
    target_include_directories(bw_lvgl PUBLIC
        ${BW_TPHONE_CONFIG_DIR}
        ${BW_TPHONE_LVGL_DIR}
        ${BW_TPHONE_LVGL_DIR}/src
    )
    target_compile_definitions(bw_lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE=1)
    # Enforce zero FPU/NEON leakage in GUI library
    target_compile_options(bw_lvgl PRIVATE -O2 -fno-tree-vectorize -mgeneral-regs-only -Wno-unused-parameter)

    set(BW_SPIM_SOURCES
        ${BW_TPHONE_SPIM_DIR}/source/src/spim_ch.c
        ${BW_TPHONE_SPIM_DIR}/source/src/spim_ch_py9k.c
        ${BW_TPHONE_SPIM_DIR}/source/src/spim_english.c
        ${BW_TPHONE_SPIM_DIR}/source/src/spim_spells.c
        ${BW_TPHONE_SPIM_DIR}/source/src/spim_spells9k.c
    )
    add_library(bw_spim STATIC ${BW_SPIM_SOURCES})
    target_include_directories(bw_spim PUBLIC
        ${BW_TPHONE_SPIM_DIR}/include
        ${BW_TPHONE_SPIM_DIR}/source/inc
        ${FREERTOS_KERNEL_INCLUDES}
        ${PORT_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry
        ${BW_DIAG_INCLUDE_DIRS}
    )
    # Compile SPIM with C11 u"..." literals and strictly zero FPU/NEON leakage
    target_compile_options(bw_spim PRIVATE
        -std=gnu11 -O2 -fno-tree-vectorize -mgeneral-regs-only
        -Wno-pointer-sign -Wno-unused-variable -Wno-unused-function
        -Wno-unused-parameter -Wno-implicit-function-declaration
    )

    set_source_files_properties(${BW_TPHONE_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-O2;-fno-tree-vectorize;-mgeneral-regs-only"
    )
endif()
