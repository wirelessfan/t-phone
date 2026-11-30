# Shared package handling and reboot remain available for local Web upgrades.
set(BW_OTA_SOURCES
    ${REPO_ROOT}/recovery/src/private/recovery_crypto.c
    ${CMAKE_BINARY_DIR}/../recovery/product_ota_key.c
    ${CMAKE_CURRENT_LIST_DIR}/src/bw_ota.c
)

# Online OTA client and its CLI follow the existing HTTP OTA switch.
set(BW_OTA_HTTP_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/ota_http_client.c
    ${CMAKE_CURRENT_LIST_DIR}/src/ota_http_cli.c
)

set(BW_OTA_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
