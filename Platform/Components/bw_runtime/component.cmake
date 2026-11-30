# t4mod runtime helpers which do not belong to a product or board.
set(U560_RUNTIME_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/system.c
    ${CMAKE_CURRENT_LIST_DIR}/src/strcmp.c
    ${CMAKE_CURRENT_LIST_DIR}/src/rtos_malloc_shim.c
    ${CMAKE_CURRENT_LIST_DIR}/src/tick.c
    ${CMAKE_CURRENT_LIST_DIR}/src/rtos_common_hooks.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_vsleep_profile.c
)

set(U560_RUNTIME_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
