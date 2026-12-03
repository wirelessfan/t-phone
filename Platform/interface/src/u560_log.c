/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_log.c
Description : SDK logging controls and log access.
History:
***************************************************************************/

#include "u560_mod.h"
#include "basic_io.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { LOG_SLOTS = 16, LOG_BYTES = 160 };
static const char * const pcGroupNames[U560_LOG_GROUP_COUNT] = {
    [U560_LOG_GLOBAL] = "GLOBAL",
    [U560_LOG_UART] = "UART",
    [U560_LOG_USB] = "USB",
    [U560_LOG_AT] = "AT",
    [U560_LOG_MODEM] = "MODEM",
    [U560_LOG_OTA] = "OTA",
    [U560_LOG_DRIVER] = "DRIVER"
};
static const char * const pcLevelNames[] = {
    [U560_LOG_OFF] = "OFF",
    [U560_LOG_ERROR] = "ERROR",
    [U560_LOG_WARN] = "WARN",
    [U560_LOG_INFO] = "INFO",
    [U560_LOG_DEBUG] = "DEBUG",
    [U560_LOG_VERBOSE] = "VERBOSE"
};
static uint8_t ucThreshold[U560_LOG_GROUP_COUNT];
static uint8_t ucOverride[U560_LOG_GROUP_COUNT];
#define U560_DEFAULT_LOG_LEVEL U560_LOG_INFO
static u560_log_level_t xDefaultLevel = U560_DEFAULT_LOG_LEVEL;
static char pcLog[LOG_SLOTS][LOG_BYTES];
static unsigned int uxHead, uxCount;
static uint32_t ulDropped;

int u560_log_set(u560_log_group_t group, u560_log_level_t level)
{
    if ((unsigned)group >= U560_LOG_GROUP_COUNT || (unsigned)level > U560_LOG_VERBOSE) {
        return -1;
    }
    taskENTER_CRITICAL();
    if (group == U560_LOG_GLOBAL) {
        xDefaultLevel = level;
    } else {
        ucOverride[group] = 1;
        ucThreshold[group] = level;
    }
    taskEXIT_CRITICAL();
    return 0;
}

int u560_log_get(u560_log_group_t group)
{
    if ((unsigned)group >= U560_LOG_GROUP_COUNT) {
        return -1;
    }
    taskENTER_CRITICAL();
    int level = ucOverride[group] ? ucThreshold[group] : xDefaultLevel;
    taskEXIT_CRITICAL();
    return level;
}

void u560_log_reset(u560_log_group_t group)
{
    if ((unsigned)group < U560_LOG_GROUP_COUNT) {
        taskENTER_CRITICAL();
        ucOverride[group] = 0;
        if (group == U560_LOG_GLOBAL) {
            xDefaultLevel = U560_DEFAULT_LOG_LEVEL;
        }
        taskEXIT_CRITICAL();
    }
}

void u560_log_printf(u560_log_group_t group, u560_log_level_t level,
                     const char *fmt, ...)
{
    char line[LOG_BYTES];
    int threshold = u560_log_get(group);
    if (!fmt || threshold < 0 || level == U560_LOG_OFF || (unsigned)level > (unsigned)threshold) {
        return;
    }
    int prefix = snprintf(line, sizeof(line), "[%s/%s] ", pcGroupNames[group], pcLevelNames[level]);
    if (prefix < 0 || (size_t)prefix >= sizeof(line)) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(line + prefix, sizeof(line) - prefix, fmt, args);
    va_end(args);
    size_t size = strlen(line) + 1U;
    taskENTER_CRITICAL();
    if (uxCount == LOG_SLOTS) {
        ulDropped++;
    } else {
        memcpy(pcLog[(uxHead + uxCount) % LOG_SLOTS], line, size);
        uxCount++;
    }
    taskEXIT_CRITICAL();
    io_printf("%s%s", line, (size > 1U && line[size - 2U] == '\n') ? "" : "\r\n");
}

int u560_log_read(char *out, size_t capacity)
{
    if (!out || capacity < 2U) {
        return -1;
    }
    taskENTER_CRITICAL();
    size_t count = 0;
    if (uxCount) {
        count = strlen(pcLog[uxHead]);
        if (count >= capacity) {
            count = capacity - 1U;
        }
        memcpy(out, pcLog[uxHead], count);
        uxHead = (uxHead + 1U) % LOG_SLOTS;
        uxCount--;
    }
    out[count] = 0;
    taskEXIT_CRITICAL();
    return (int)count;
}

uint32_t u560_log_dropped(void)
{
    return ulDropped;
}

/* Disk layout: version, global threshold, then overrides (0xff = inherit). */
int u560_log_save(void)
{
    uint8_t record[U560_LOG_GROUP_COUNT + 1U];
    record[0] = 1U;
    taskENTER_CRITICAL();
    record[1] = xDefaultLevel;
    for (unsigned i = 1; i < U560_LOG_GROUP_COUNT; i++) {
        record[i + 1U] = ucOverride[i] ? ucThreshold[i] : 0xffU;
    }
    taskEXIT_CRITICAL();
    return u560_data_write("/mod_log.cfg", record, sizeof(record)) == sizeof(record) ? 0 : -1;
}

int u560_log_restore(void)
{
    uint8_t record[U560_LOG_GROUP_COUNT + 1U];
    if (u560_data_read("/mod_log.cfg", record, sizeof(record)) != sizeof(record) ||
        record[0] != 1U || record[1] > U560_LOG_VERBOSE) {
        return -1;
    }
    for (unsigned i = 1; i < U560_LOG_GROUP_COUNT; i++) {
        if (record[i + 1U] != 0xffU && record[i + 1U] > U560_LOG_VERBOSE) {
            return -1;
        }
    }
    taskENTER_CRITICAL();
    xDefaultLevel = record[1];
    for (unsigned i = 1; i < U560_LOG_GROUP_COUNT; i++) {
        ucOverride[i] = record[i + 1U] != 0xffU;
        ucThreshold[i] = record[i + 1U];
    }
    taskEXIT_CRITICAL();
    return 0;
}
