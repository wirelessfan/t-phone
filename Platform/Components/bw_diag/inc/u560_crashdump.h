/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_crashdump.h
Description : Crash dump collection and transfer.
History:
***************************************************************************/

#ifndef U560_CRASHDUMP_H
#define U560_CRASHDUMP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define U560_CRASHDUMP_MAX_REGIONS 16U

typedef struct
{
    const char *name;
    const void *addr;
    uint32_t len;
    uint32_t flags;
} u560_crashdump_region_t;

typedef struct
{
    uint32_t crash_seen;
    uint32_t crash_kind;
    uint32_t dump_requested;
    uint32_t dump_active;
    uint32_t dump_id;
    uint32_t region_count;
    uint32_t region_index;
    uint32_t region_offset;
    uint32_t total_bytes;
    uint32_t sent_bytes;
} u560_crashdump_status_t;

void u560_crashdump_init(const u560_crashdump_region_t *regions, uint32_t count);
void u560_crashdump_prepare_runtime_regions(uint32_t current_sp,
                                            uint32_t replay_sp,
                                            uint32_t replay_fp);
void u560_crashdump_notify_crash(uint32_t crash_kind);
int u560_crashdump_poll_service(void);
int u560_crashdump_usb_poll_enabled(void);
void u560_crashdump_request_redump(void);
void u560_crashdump_request_status_frame(void);
void u560_crashdump_get_status(u560_crashdump_status_t *status);
int u560_crashdump_handle_cmd_payload(const void *payload, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* U560_CRASHDUMP_H */
