# Lightweight lwIP initialization shared by all t4mod products.
set(BW_NETWORK_SERVICES_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_5gnet.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_netmgr.c
    ${CMAKE_CURRENT_LIST_DIR}/src/dhcp_server.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_lwip_init.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_dhcp6_server.c
    ${CMAKE_CURRENT_LIST_DIR}/src/u560_ra_server.c
)

set(BW_NETWORK_SERVICES_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
