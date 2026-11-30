# Common FreeRTOS kernel definitions for freertos_allinone projects.

get_filename_component(FREERTOS_ALLINONE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(FREERTOS_KERNEL_DIR "${FREERTOS_ALLINONE_ROOT}/Platform/Os/FreeRTOS/Source")

set(FREERTOS_KERNEL_SOURCES
    ${FREERTOS_KERNEL_DIR}/tasks.c
    ${FREERTOS_KERNEL_DIR}/queue.c
    ${FREERTOS_KERNEL_DIR}/list.c
    ${FREERTOS_KERNEL_DIR}/timers.c
    ${FREERTOS_KERNEL_DIR}/event_groups.c
    ${FREERTOS_KERNEL_DIR}/stream_buffer.c
    ${FREERTOS_KERNEL_DIR}/portable/MemMang/heap_4.c
)

set(FREERTOS_KERNEL_INCLUDES
    ${FREERTOS_KERNEL_DIR}/include
)

# Optional repo-level printf component used by multiple ports.
set(RTOS_COMMON_COMPONENT_FILE "${FREERTOS_ALLINONE_ROOT}/Platform/Components/bw_mini_printf/component.cmake")
if(EXISTS "${RTOS_COMMON_COMPONENT_FILE}")
    include("${RTOS_COMMON_COMPONENT_FILE}")
endif()

function(rtos_add_common_lib target_name)
    if(DEFINED RTOS_COMMON_COMPONENT_CMAKELISTS AND EXISTS "${RTOS_COMMON_COMPONENT_CMAKELISTS}")
        if(NOT DEFINED RTOS_COMMON_COMPONENT_TARGET)
            set(RTOS_COMMON_COMPONENT_TARGET rtos_common)
        endif()
        if(NOT TARGET ${RTOS_COMMON_COMPONENT_TARGET})
            add_subdirectory("${RTOS_COMMON_COMPONENT_DIR}" "${CMAKE_BINARY_DIR}/${RTOS_COMMON_COMPONENT_TARGET}")
        endif()
        target_link_libraries(${target_name} PRIVATE ${RTOS_COMMON_COMPONENT_TARGET})
    endif()
endfunction()
