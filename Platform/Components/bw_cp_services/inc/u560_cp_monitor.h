/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_monitor.h
Description : CP status monitoring and diagnostics.
History:
***************************************************************************/

#ifndef U560_CP_MONITOR_H
#define U560_CP_MONITOR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint32_t started;
    uint32_t notify_count;
    uint32_t wake_count;
    uint32_t bytes_seen;
    uint32_t frames_seen;
    uint32_t assert_seen;
    uint32_t phy_assert_seen;
    uint32_t parse_resync;
    uint32_t bad_csum;
    uint32_t oversize;
    uint32_t stream_overflow;
    uint32_t last_type;
    uint32_t last_flags;
    uint32_t last_len;
    uint32_t last_seq;
    uint32_t last_rtc32k;
    uint32_t last_reason;
    uint32_t last_silent_reset;
    char last_text_tail[41];
} u560_cp_monitor_diag_t;

int u560_cp_monitor_start(void);
int u560_cp_monitor_set_external_feed(int enable);
int u560_cp_monitor_feed_bytes(const uint8_t *data, size_t len);
void u560_cp_monitor_get_diag(u560_cp_monitor_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* U560_CP_MONITOR_H */
