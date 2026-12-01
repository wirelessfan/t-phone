# adapters.  Hardware-specific transport calls are kept behind existing U560
# driver APIs; no product/board source is included here.
set(BW_DIAG_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_crash_info.c
    ${CMAKE_CURRENT_LIST_DIR}/src/bg_log.c
    ${CMAKE_CURRENT_LIST_DIR}/src/crash_diag.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_crashdump.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_task_profile_diag.c
)
if(U560_ENABLE_AP_CRASH_STORE)
    list(APPEND BW_DIAG_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/ap_crash_store.c)
endif()

set(BW_DIAG_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
