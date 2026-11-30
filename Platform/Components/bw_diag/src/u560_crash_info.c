#include "u560_crash_info.h"

#include "FreeRTOS.h"
#include "task.h"
#include "ap_version.h"
#include "ap_version_autogen.h"
#include "system_time_service.h"

#include <stdio.h>

static void prvCopyField(char *dst, size_t size, const char *src)
{
    while ((size > 1u) && (*src != '\0'))
    {
        unsigned char ch = (unsigned char)*src++;
        *dst++ = ((ch < 0x20u) || (ch == 0x7fu)) ? '?' : (char)ch;
        size--;
    }
    *dst = '\0';
}

void u560_crash_info_read_modem(u560_crash_modem_info_t *modem)
{
    *modem = (u560_crash_modem_info_t){0};
}

void u560_crash_info_capture(u560_crash_info_t *info)
{
    *info = (u560_crash_info_t){0};
    info->tick = xTaskGetTickCount();
    info->tick_ms = portTICK_PERIOD_MS;
    info->time_source = UINT32_MAX;
    prvCopyField(info->ap_version, sizeof(info->ap_version), ap_version_banner());
    prvCopyField(info->rtos_version, sizeof(info->rtos_version), tskKERNEL_VERSION_NUMBER);
    prvCopyField(info->board, sizeof(info->board), AP_PRODUCT_NAME);
    prvCopyField(info->model, sizeof(info->model), AP_MODEL_NAME);
    u560_crash_info_read_modem(&info->modem);
}

void u560_crash_info_capture_task(u560_crash_info_t *info)
{
    u560_system_time_status_t time_status;

    taskENTER_CRITICAL();
    u560_crash_info_capture(info);
    taskEXIT_CRITICAL();
    if (u560_system_time_get_status(&time_status) == 0)
    {
        info->utc = time_status.current_utc_sec;
        info->time_source = (uint32_t)time_status.source;
    }
}

int u560_crash_info_format(char *text, size_t size, const u560_crash_info_t *info,
                           const uint32_t *cp_sequence)
{
    char timestamp[32] = "unknown";
    const char *source;
    u560_wall_clock_t utc;
    int length;

    switch (info->time_source)
    {
        case U560_TIME_SOURCE_NTP:      source = "ntp"; break;
        case U560_TIME_SOURCE_MANUAL:   source = "manual"; break;
        case U560_TIME_SOURCE_RESTORED: source = "restored (not freshly synced)"; break;
        case U560_TIME_SOURCE_DEFAULT:  source = "default (not synced)"; break;
        default:                       source = "unavailable"; break;
    }
    if ((info->time_source <= U560_TIME_SOURCE_NTP) &&
        (u560_system_time_utc_to_local(info->utc, 0, &utc) == 0))
    {
        (void)snprintf(timestamp, sizeof(timestamp), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                       utc.year, utc.month, utc.day, utc.hour, utc.minute, utc.second);
    }

    length = snprintf(text, size,
                      "%s\nCP_version=%s\nFreeRTOS_version=%s\nBoard=%s\nModel=%s\nWiFi=%s\nIMSI=%s\n"
                      "assert_time_utc=%s\ntime_source=%s\ntime_basis=%s\n"
                      "ap_observed_tick=%lu\ntick_period_ms=%lu\n",
                      info->ap_version, info->modem.cp_version[0] ? info->modem.cp_version : "unknown (not cached)",
                      info->rtos_version, info->board, info->model, info->wifi, info->modem.imsi, timestamp, source,
                      cp_sequence ? "AP first observation; CP generation timestamp unavailable" : "AP crash capture",
                      (unsigned long)info->tick, (unsigned long)info->tick_ms);
    if ((length < 0) || ((size_t)length >= size))
    {
        return -1;
    }
    if (cp_sequence != NULL)
    {
        int extra = snprintf(text + length, size - (size_t)length, "cp_assert_sequence=%lu\n",
                             (unsigned long)*cp_sequence);
        if ((extra < 0) || ((size_t)extra >= size - (size_t)length))
        {
            return -1;
        }
        length += extra;
    }
    return length;
}
