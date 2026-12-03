/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_crash_info.h
Description : Capture and formatting of crash information.
History:
***************************************************************************/

#ifndef U560_CRASH_INFO_H
#define U560_CRASH_INFO_H

#include <stddef.h>
#include <stdint.h>

#define U560_CRASH_INFO_TEXT_SIZE 640u

typedef struct
{
    char cp_version[96];
    char imsi[32];
} u560_crash_modem_info_t;

typedef struct
{
    uint64_t reserved0; /* Preserve the retained AP record layout. */
    uint32_t tick;
    uint32_t tick_ms;
    uint32_t reserved1;
    char ap_version[128];
    char rtos_version[16];
    char board[32];
    char model[16];
    char wifi[32];
    u560_crash_modem_info_t modem;
} u560_crash_info_t;

/* Call with task switching excluded. */
void u560_crash_info_read_modem(u560_crash_modem_info_t *modem);
void u560_crash_info_capture(u560_crash_info_t *info);
int u560_crash_info_format(char *text, size_t size, const u560_crash_info_t *info,
                           const uint32_t *cp_sequence);

#endif /* U560_CRASH_INFO_H */
