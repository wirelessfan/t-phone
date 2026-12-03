/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ota_http_cli.c
Description : CLI commands for HTTP firmware updates.
History:
***************************************************************************/

#include "ota_http_cli.h"

#include "bw_ota.h"
#include "ota_http_client.h"

#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"
#include "task.h"

#include "bsp_uart.h"
#include "basic_io.h"

#include <stdio.h>
#include <string.h>

#define OTA_CLI_WAIT_POLL_MS         200u
#define OTA_CLI_WAIT_LOG_MS          5000u

static char s_ota_cli_line[256];

static BaseType_t ota_cli_param_eq(const char *p, BaseType_t n, const char *exp)
{
    size_t en;
    if ((p == NULL) || (exp == NULL)) {
        return pdFALSE;
    }
    en = strlen(exp);
    return ((size_t)n == en) && (strncmp(p, exp, en) == 0);
}

static void ota_cli_emit_line(const char *line)
{
    if (line != NULL) {
        bsp_uart_write(line, (int)strlen(line));
    }
}

static void ota_cli_wait_stage(mifi_ota_http_stage_t stage)
{
    mifi_ota_http_state_t state;

    do {
        vTaskDelay(pdMS_TO_TICKS(OTA_CLI_WAIT_POLL_MS));
        memset(&state, 0, sizeof(state));
        mifi_ota_http_get_state(&state);
    } while (state.stage == stage);
}

static void ota_cli_wait_download(void)
{
    mifi_ota_http_state_t state;
    uint32_t wait_ms = 0u;

    do {
        vTaskDelay(pdMS_TO_TICKS(OTA_CLI_WAIT_POLL_MS));
        memset(&state, 0, sizeof(state));
        mifi_ota_http_get_state(&state);
        wait_ms += OTA_CLI_WAIT_POLL_MS;
        if (wait_ms >= OTA_CLI_WAIT_LOG_MS) {
            wait_ms = 0u;
            io_printf("ota auto wait: stage=%s bytes=%lu/%lu rc=%d error=%s\r\n",
                      mifi_ota_http_stage_name(state.stage),
                      (unsigned long)state.bytes,
                      (unsigned long)state.total,
                      state.last_rc,
                      state.error[0] ? state.error : "-");
        }
    } while ((state.stage == MIFI_OTA_HTTP_DOWNLOADING) ||
             (state.stage == MIFI_OTA_HTTP_VALIDATING) ||
             (state.stage == MIFI_OTA_HTTP_STAGED));
}

static BaseType_t prvOtaCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *subcmd;
    BaseType_t sub_len;
    int rc;

    subcmd = FreeRTOS_CLIGetParameter(pcCommandString, 1, &sub_len);
    if (subcmd == NULL) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: ota check | ota auto | ota status\r\n");
        return pdFALSE;
    }

    if (ota_cli_param_eq(subcmd, sub_len, "check")) {
        const ota_http_update_info_t *info;
        mifi_ota_http_state_t state;
        char err[64] = {0};

        rc = mifi_ota_http_check_start(err, sizeof(err));
        if (rc != 0) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota check failed: rc=%d (%s)\r\n",
                           rc,
                           err[0] ? err : "start failed");
            return pdFALSE;
        }
        ota_cli_wait_stage(MIFI_OTA_HTTP_CHECKING);
        memset(&state, 0, sizeof(state));
        mifi_ota_http_get_state(&state);
        if ((state.stage == MIFI_OTA_HTTP_FAILED) || (state.last_rc != OTA_HTTP_OK)) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota check failed: rc=%d (%s)\r\n",
                           state.last_rc,
                           state.error[0] ? state.error : "unknown");
            return pdFALSE;
        }

        info = ota_http_get_last_update_info();
        if (info == NULL) {
            (void)snprintf(pcWriteBuffer, xWriteBufferLen, "ota check failed: no cached info\r\n");
            return pdFALSE;
        }
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "ota check ok: code=%d update=%u latest=%s type=%s\r\n",
                       info->code,
                       (unsigned)info->update,
                       info->latest_version[0] ? info->latest_version : "-",
                       info->firmware_type[0] ? info->firmware_type : "-");

        (void)snprintf(s_ota_cli_line,
                       sizeof(s_ota_cli_line),
                       "ota check: url=");
        ota_cli_emit_line(s_ota_cli_line);
        ota_cli_emit_line(info->firmware_url[0] ? info->firmware_url : "-");
        ota_cli_emit_line("\r\n");
        (void)snprintf(s_ota_cli_line,
                       sizeof(s_ota_cli_line),
                       "ota check: sha256=%s\r\n",
                       info->sha256[0] ? info->sha256 : "-");
        ota_cli_emit_line(s_ota_cli_line);
        return pdFALSE;
    }

    if (ota_cli_param_eq(subcmd, sub_len, "auto")) {
        mifi_ota_http_state_t state;
        const ota_http_update_info_t *info;
        char err[64] = {0};

        rc = mifi_ota_http_check_start(err, sizeof(err));
        if (rc != 0) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota auto failed: %s\r\n",
                           err[0] ? err : "start failed");
            return pdFALSE;
        }
        ota_cli_wait_stage(MIFI_OTA_HTTP_CHECKING);

        memset(&state, 0, sizeof(state));
        mifi_ota_http_get_state(&state);
        info = ota_http_get_last_update_info();
        if ((state.stage == MIFI_OTA_HTTP_FAILED) || (state.last_rc != OTA_HTTP_OK)) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota auto failed: %s\r\n",
                           state.error[0] ? state.error : "check failed");
            return pdFALSE;
        }
        if ((info == NULL) || (info->update == 0U)) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota auto: no update latest=%s type=%s\r\n",
                           ((info != NULL) && info->latest_version[0]) ? info->latest_version : "-",
                           ((info != NULL) && info->firmware_type[0]) ? info->firmware_type : "-");
            return pdFALSE;
        }

        rc = mifi_ota_http_start_cached(err, sizeof(err));
        if (rc != 0) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota auto failed: %s\r\n",
                           err[0] ? err : "start download failed");
            return pdFALSE;
        }
        ota_cli_wait_download();

        memset(&state, 0, sizeof(state));
        mifi_ota_http_get_state(&state);
        if ((state.stage == MIFI_OTA_HTTP_FAILED) || (state.last_rc < 0)) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota auto failed: %s\r\n",
                           state.error[0] ? state.error : "unknown");
            return pdFALSE;
        }

        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "ota auto ok: reboot scheduled latest=%s type=%s\r\n",
                       info->latest_version[0] ? info->latest_version : "-",
                       info->firmware_type[0] ? info->firmware_type : "-");
        return pdFALSE;
    }

    if (ota_cli_param_eq(subcmd, sub_len, "status")) {
        mifi_ota_http_state_t state;
        const ota_http_update_info_t *info;

        memset(&state, 0, sizeof(state));
        mifi_ota_http_get_state(&state);
        info = ota_http_get_last_update_info();
        if (info == NULL) {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "ota status: stage=%s bytes=%lu/%lu rc=%d error=%s\r\n",
                           mifi_ota_http_stage_name(state.stage),
                           (unsigned long)state.bytes,
                           (unsigned long)state.total,
                           state.last_rc,
                           state.error[0] ? state.error : "-");
            return pdFALSE;
        }
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "ota status: stage=%s update=%u latest=%s type=%s bytes=%lu/%lu rc=%d\r\n",
                       mifi_ota_http_stage_name(state.stage),
                       (unsigned)info->update,
                       info->latest_version[0] ? info->latest_version : "-",
                       info->firmware_type[0] ? info->firmware_type : "-",
                       (unsigned long)state.bytes,
                       (unsigned long)state.total,
                       state.last_rc);
        (void)snprintf(s_ota_cli_line,
                       sizeof(s_ota_cli_line),
                       "ota status: url=");
        ota_cli_emit_line(s_ota_cli_line);
        ota_cli_emit_line(info->firmware_url[0] ? info->firmware_url : "-");
        ota_cli_emit_line(" sha256=");
        ota_cli_emit_line(info->sha256[0] ? info->sha256 : "-");
        ota_cli_emit_line("\r\n");
        return pdFALSE;
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "usage: ota check | ota auto | ota status\r\n");
    return pdFALSE;
}

static const CLI_Command_Definition_t xOtaCommand = {
    "ota",
    "ota check\r\nota auto\r\nota status\r\n",
    prvOtaCommand,
    -1
};

void ota_http_cli_register(void)
{
    (void)FreeRTOS_CLIRegisterCommand(&xOtaCommand);
}
