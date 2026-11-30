set(BW_CP_SERVICES_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_cp_monitor.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_cp_idle_tx_diag.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_cplog_trace_relay.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_cp_assert_store.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_cp_assert_pages.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_cp_assert_reason.c
)

set(BW_CP_SERVICES_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
    ${U560_IPC_INCLUDE_DIR}
)
