/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_ota.h
Description : OTA package staging and installation requests.
History:
***************************************************************************/

#ifndef BW_OTA_H
#define BW_OTA_H

#include <stddef.h>
#include <stdint.h>

#include "recovery_ota.h"
#if ( ENABLE_U560_OTA_HTTP == 1 )
    #include "ota_http_client.h"
#endif

int mifi_ota_package_begin(uint32_t package_size, char *err, size_t err_sz);
int mifi_ota_package_write(uint32_t offset, const void *data, uint32_t len,
                           char *err, size_t err_sz);
int mifi_ota_package_finish(uint32_t package_size, ota_header_t *out_header,
                            char *err, size_t err_sz);
int mifi_ota_start_from_staged_package(ota_header_t *out_header,
                                       char *err, size_t err_sz);

#if ( ENABLE_U560_OTA_HTTP == 1 )
typedef enum {
    MIFI_OTA_HTTP_IDLE = 0,
    MIFI_OTA_HTTP_CHECKING,
    MIFI_OTA_HTTP_DOWNLOADING,
    MIFI_OTA_HTTP_VALIDATING,
    MIFI_OTA_HTTP_STAGED,
    MIFI_OTA_HTTP_REBOOTING,
    MIFI_OTA_HTTP_FAILED
} mifi_ota_http_stage_t;

typedef struct {
    mifi_ota_http_stage_t stage;
    uint32_t bytes;
    uint32_t total;
    int last_rc;
    char firmware_type[24];
    char error[64];
} mifi_ota_http_state_t;

int mifi_ota_http_download_to_flash(const ota_http_update_info_t *update_info,
                                    ota_header_t *out_header,
                                    char *err, size_t err_sz);
int mifi_ota_http_upgrade_default(ota_header_t *out_header,
                                  char *err, size_t err_sz);
int mifi_ota_http_check_start(char *err, size_t err_sz);
int mifi_ota_http_start_cached(char *err, size_t err_sz);
void mifi_ota_http_get_state(mifi_ota_http_state_t *out_state);
const char *mifi_ota_http_stage_name(mifi_ota_http_stage_t stage);

/* Keep the Web upload connection private while sharing its busy state. */
int mifi_ota_http_is_busy(void);
void mifi_ota_local_upload_set_active(uint8_t active);
#endif

int mifi_cgi_schedule_reboot(void);
int mifi_ota_schedule_factory_reset(void);

#endif /* BW_OTA_H */
