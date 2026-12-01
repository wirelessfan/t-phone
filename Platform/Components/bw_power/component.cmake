# AP sleep control, tickless timing, and wake profiling.
set(BW_POWER_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_sleep_ctrl.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_deepsleep.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_wakelock.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_light_sleep.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_sleep_cli.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/tick.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/u560_vsleep_profile.c
)

set(BW_POWER_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
