# Cortex-A7 runtime, battery monitoring, and charging policy.
set(U560_RUNTIME_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/system.c
    ${CMAKE_CURRENT_LIST_DIR}/src/strcmp.c
    ${CMAKE_CURRENT_LIST_DIR}/src/rtos_common_hooks.c
    ${CMAKE_CURRENT_LIST_DIR}/src/lowbatt_boot_gate.c
    ${CMAKE_CURRENT_LIST_DIR}/src/poweroff_charge.c
    ${CMAKE_CURRENT_LIST_DIR}/src/runtime_power.c
)

set(U560_RUNTIME_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
