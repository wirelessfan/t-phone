# Shared memory helpers and netbuf accounting.  This component has no board
# or product dependency; products only select it through the framework.
set(BW_MEMORY_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_memcpy.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_netbuf_budget.c
)

set(BW_MEMORY_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
