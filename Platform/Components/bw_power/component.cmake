# AP sleep, runtime power, and power-off charging services.
set(BW_POWER_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_sleep_ctrl.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_deepsleep.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_wakelock.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_light_sleep.c
    ${CMAKE_CURRENT_LIST_DIR}/src/sleep/ap_sleep_cli.c
    ${CMAKE_CURRENT_LIST_DIR}/src/poweroff_charge.c
    ${CMAKE_CURRENT_LIST_DIR}/src/runtime_power.c
    ${CMAKE_CURRENT_LIST_DIR}/src/lowbatt_boot_gate.c
)

set(BW_POWER_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
