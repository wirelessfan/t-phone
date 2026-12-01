# Heap allocation, memory copy, and network buffers.
set(BW_MEMORY_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/rtos_malloc_shim.c
    ${CMAKE_CURRENT_LIST_DIR}/src/uni_netbuf.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_memcpy.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_netbuf_budget.c
)

set(BW_MEMORY_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
