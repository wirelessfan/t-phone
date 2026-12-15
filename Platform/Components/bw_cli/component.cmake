# Common FreeRTOS-Plus-CLI command shell and t4mod service commands.
set(BW_CLI_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/cli_app.c
    ${CMAKE_CURRENT_LIST_DIR}/src/netmgr_cli.c
    ${CMAKE_CURRENT_LIST_DIR}/src/cli_fs.c
    ${CMAKE_CURRENT_LIST_DIR}/src/mdm_chanctl_cli.c
)

set(BW_CLI_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
