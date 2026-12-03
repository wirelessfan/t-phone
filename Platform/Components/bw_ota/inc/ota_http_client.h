/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ota_http_client.h
Description : Firmware update checks and downloads over HTTP.
History:
***************************************************************************/

#ifndef OTA_HTTP_CLIENT_H
#define OTA_HTTP_CLIENT_H

#include <stdint.h>

typedef int (*ota_http_chunk_cb_t)(const uint8_t *data, uint32_t len, void *user);

typedef struct {
    int code;
    uint8_t update;
    uint8_t force;
    char latest_version[64];
    char firmware_url[256];
    char sha256[65];
    char firmware_type[24];
    uint8_t integrity_verification_enabled;
    char message[96];
    char error_code[48];
} ota_http_update_info_t;

typedef struct {
    const char *server_url;
    const char *api_key;
    const char *model;
    const char *version;
    const char *mac;
    const char *supported_firmware_types;
} ota_http_static_cfg_t;

enum {
    OTA_HTTP_OK = 0,
    OTA_HTTP_ERR_PARAM = -1,
    OTA_HTTP_ERR_URL = -2,
    OTA_HTTP_ERR_RESOLVE = -3,
    OTA_HTTP_ERR_SOCKET = -4,
    OTA_HTTP_ERR_CONNECT = -5,
    OTA_HTTP_ERR_SEND = -6,
    OTA_HTTP_ERR_RECV = -7,
    OTA_HTTP_ERR_RESPONSE = -8,
    OTA_HTTP_ERR_JSON = -9,
    OTA_HTTP_ERR_HTTP_STATUS = -10,
    OTA_HTTP_ERR_SHA256_UNSUPPORTED = -11,
    OTA_HTTP_ERR_SHA256_MISMATCH = -12,
    OTA_HTTP_ERR_ABORTED = -13,
    OTA_HTTP_ERR_BUSY = -14,
    OTA_HTTP_ERR_UNSUPPORTED = -15,
    OTA_HTTP_ERR_OVERFLOW = -16,
    OTA_HTTP_ERR_TLS = -17,
    OTA_HTTP_ERR_TLS_CERT = -18,
    OTA_HTTP_ERR_NO_MEM = -19
};

int ota_http_check_update(const char *server_base_url,
                          const char *model,
                          const char *version,
                          const char *mac,
                          const char *api_key,
                          const char *supported_types,
                          ota_http_update_info_t *out_info);

int ota_http_download_stream(const char *firmware_url,
                             const char *expected_sha256,
                             ota_http_chunk_cb_t chunk_cb,
                             void *chunk_user,
                             uint32_t *out_total_bytes,
                             char out_sha256_hex[65]);
int ota_http_download_update_stream(const ota_http_update_info_t *update_info,
                                    ota_http_chunk_cb_t chunk_cb,
                                    void *chunk_user,
                                    uint32_t *out_total_bytes,
                                    char out_sha256_hex[65]);

const ota_http_static_cfg_t *ota_http_get_default_cfg(void);
int ota_http_check_update_default(ota_http_update_info_t *out_info);
int ota_http_check_update_default_cached(void);
int ota_http_last_update_ready_to_download(void);
const ota_http_update_info_t *ota_http_get_last_update_info(void);

const char *ota_http_errstr(int rc);

#endif /* OTA_HTTP_CLIENT_H */
