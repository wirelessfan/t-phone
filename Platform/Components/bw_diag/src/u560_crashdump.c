/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_crashdump.c
Description : Crash dump collection and transfer.
History:
***************************************************************************/

#include "u560_crashdump.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "basic_io.h"
#include "bsp_uart.h"
#include "crash_diag.h"
#include "u560_addr.h"
#ifndef ENABLE_U560_USB
#define ENABLE_U560_USB 0
#endif

#if (ENABLE_U560_USB == 1)
#include "usb_cdc_handle.h"
#include "usb_diag.h"
#include "usb_diag_protocol.h"
#endif

#define U560_CRASHDUMP_SESSION_ID     0x4352444DU
#define U560_CRASHDUMP_NAME_MAX       31U
#define U560_CRASHDUMP_LOG_STRIDE     (256U * 1024U)

#if (ENABLE_U560_USB == 1)
/* Keep fatal-path USB work bounded even when the shared transport supports
 * larger frames.  The 16 KiB frame includes the 64-byte page header. */
#define U560_CRASHDUMP_FRAME_SIZE     (16U * 1024U)
#define U560_CRASHDUMP_CHUNK_DATA_MAX (U560_CRASHDUMP_FRAME_SIZE - USB_DIAG_V1_PAGE_HEADER_LEN - sizeof(usb_diag_crash_chunk_v1_t))
/* Keep 16 KiB chunks for link reliability, but acknowledge every 256 KiB to
 * avoid serializing the dump behind an excessive number of host round trips. */
#define U560_CRASHDUMP_BLOCK_SIZE     (256U * 1024U)
#define U560_CRASHDUMP_PREPARE_SLICE  (4U * 1024U)
#define U560_CRASHDUMP_BLOCK_MAX_CHUNKS \
    ((U560_CRASHDUMP_BLOCK_SIZE + U560_CRASHDUMP_CHUNK_DATA_MAX - 1U) / U560_CRASHDUMP_CHUNK_DATA_MAX)
_Static_assert(U560_CRASHDUMP_BLOCK_MAX_CHUNKS <= 32U,
               "Crash dump block bitmap supports at most 32 chunks");
#define U560_CRASHDUMP_INTER_CHUNK_DELAY_US 500U
#define U560_CRASHDUMP_BLOCK_ACK_RETRY_US 250000U
#endif

typedef struct
{
    char name[U560_CRASHDUMP_NAME_MAX + 1U];
    uintptr_t addr;
    uint32_t len;
    uint32_t flags;
} u560_crashdump_region_entry_t;

static u560_crashdump_region_entry_t s_regions[U560_CRASHDUMP_MAX_REGIONS];
static uint32_t s_region_count;
static uint32_t s_static_region_count;
static uint32_t s_crash_seen;
static uint32_t s_crash_kind;
static uint32_t s_dump_requested;
static uint32_t s_dump_active;
static uint32_t s_status_requested;
static uint32_t s_dump_id;
static uint32_t s_diag_seq;
static uint32_t s_region_index;
static uint32_t s_region_offset;
static uint32_t s_region_crc32;
static uint32_t s_region_meta_sent;
static uint32_t s_total_bytes;
static uint32_t s_sent_bytes;
static uint32_t s_last_log_sent_bytes;
static uint32_t s_usb_crash_poll_enabled;

#if (ENABLE_U560_USB == 1)
static uint32_t s_block_ack_enabled;
static uint32_t s_block_feedback_enabled;
static uint32_t s_block_start_offset;
static uint32_t s_block_len;
static uint32_t s_block_copy_left;
static uint32_t s_block_crc_offset;
static uint32_t s_block_crc32;
static uint32_t s_block_chunk_count;
static uint32_t s_block_expected_mask;
static uint32_t s_block_retry_mask;
static uint32_t s_block_waiting_ack;
static uint32_t s_block_ack_wait_us;
static uint32_t s_block_chunk_offset[U560_CRASHDUMP_BLOCK_MAX_CHUNKS];
static uint16_t s_block_chunk_len[U560_CRASHDUMP_BLOCK_MAX_CHUNKS];
static uint32_t s_block_chunk_running_crc32[U560_CRASHDUMP_BLOCK_MAX_CHUNKS];

/* Keep fatal-path DMA storage outside the first 7 MiB replay capture window. */
static uint8_t s_crashdump_tx_frame[U560_CRASHDUMP_FRAME_SIZE]
    __attribute__((section(".crashdump_uncached"), aligned(64)));

/* A block may cover live USB/runtime state.  Freeze it once so block CRC,
 * payload data, and retransmissions always describe identical bytes. */
static uint8_t s_crashdump_block_snapshot[U560_CRASHDUMP_BLOCK_SIZE]
    __attribute__((section(".crashdump_uncached"), aligned(64)));
#endif

extern void * volatile pxCurrentTCB;

static void prvWriteString(const char *text)
{
    if (text == NULL)
    {
        return;
    }

    while (*text != '\0')
    {
        bsp_uart_putc((unsigned char)*text++);
    }
}

static void prvWriteLinef(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    int len;

    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (len <= 0)
    {
        return;
    }

    prvWriteString(buf);
}

 #if (ENABLE_U560_USB == 1)
static int prvTransportReady(void)
{
    return u560_usb_transport_ready();
}
#endif

static const u560_crashdump_region_entry_t *prvCurrentRegion(void)
{
    if (s_region_index >= s_region_count)
    {
        return NULL;
    }
    return &s_regions[s_region_index];
}

static void prvComputeTotalBytes(void)
{
    uint32_t i;

    s_total_bytes = 0U;
    for (i = 0U; i < s_region_count; i++)
    {
        s_total_bytes += s_regions[i].len;
    }
}

#if (ENABLE_U560_USB == 1)
static void prvResetBlockState(void)
{
    s_block_feedback_enabled = 0U;
    s_block_start_offset = 0U;
    s_block_len = 0U;
    s_block_copy_left = 0U;
    s_block_crc_offset = 0U;
    s_block_crc32 = 0U;
    s_block_chunk_count = 0U;
    s_block_expected_mask = 0U;
    s_block_retry_mask = 0U;
    s_block_waiting_ack = 0U;
    s_block_ack_wait_us = 0U;
    memset(s_block_chunk_offset, 0, sizeof(s_block_chunk_offset));
    memset(s_block_chunk_len, 0, sizeof(s_block_chunk_len));
    memset(s_block_chunk_running_crc32, 0, sizeof(s_block_chunk_running_crc32));
}
#endif

static void prvStartDump(void)
{
    s_dump_id++;
    s_diag_seq = 0U;
    s_region_index = 0U;
    s_region_offset = 0U;
    s_region_crc32 = 0U;
    s_region_meta_sent = 0U;
    s_sent_bytes = 0U;
    s_last_log_sent_bytes = 0U;
#if (ENABLE_U560_USB == 1)
    /* The host declares this capability after opening the diagnostic port, so
     * retain it across the fatal transition and protect the first block too. */
    prvResetBlockState();
#endif
    s_dump_active = 1U;
    s_dump_requested = 0U;
    s_status_requested = 1U;
    prvComputeTotalBytes();
    prvWriteLinef("crash dump: start id=%lu regions=%lu total=%lu\r\n",
                  (unsigned long)s_dump_id,
                  (unsigned long)s_region_count,
                  (unsigned long)s_total_bytes);
}

#if (ENABLE_U560_USB == 1)
static int prvSendStatusFrame(void)
{
    usb_diag_crash_status_v1_t status;

    memset(&status, 0, sizeof(status));
    status.dump_id = s_dump_id;
    status.crash_kind = s_crash_kind;
    status.region_count = s_region_count;
    status.total_bytes = s_total_bytes;
    status.sent_bytes = s_sent_bytes;
    status.active_region_index = s_region_index;
    status.active_region_offset = s_region_offset;
    if (s_dump_active != 0U)
    {
        status.dump_state = USB_DIAG_CRASH_STATUS_ACTIVE;
    }
    else if (s_dump_requested != 0U)
    {
        status.dump_state = USB_DIAG_CRASH_STATUS_WAIT_LINK;
    }
    else if (s_crash_seen != 0U)
    {
        status.dump_state = USB_DIAG_CRASH_STATUS_DONE;
    }
    else
    {
        status.dump_state = USB_DIAG_CRASH_STATUS_IDLE;
    }

    return usb_diag_send_frame_ex(USB_DIAG_V1_TYPE_EVENT,
                                  USB_DIAG_V1_OBJ_CRASH_DUMP,
                                  USB_DIAG_CRASH_STATUS_SCHEMA_V1,
                                  USB_DIAG_V1_FLAG_NONE,
                                  U560_CRASHDUMP_SESSION_ID,
                                  ++s_diag_seq,
                                  &status,
                                  sizeof(status));
}

static int prvSendMetaFrame(const u560_crashdump_region_entry_t *region)
{
    uint8_t payload[sizeof(usb_diag_crash_meta_v1_t) + U560_CRASHDUMP_NAME_MAX + 1U];
    usb_diag_crash_meta_v1_t meta;
    size_t name_len = strlen(region->name);

    memset(&meta, 0, sizeof(meta));
    meta.dump_id = s_dump_id;
    meta.crash_kind = s_crash_kind;
    meta.region_count = s_region_count;
    meta.region_index = s_region_index;
    meta.region_addr = (uint32_t)region->addr;
    meta.region_len = region->len;
    meta.chunk_size = U560_CRASHDUMP_CHUNK_DATA_MAX;
    meta.name_len = (uint32_t)name_len;
    memcpy(payload, &meta, sizeof(meta));
    memcpy(payload + sizeof(meta), region->name, name_len);

    prvWriteLinef("crash dump: region %lu/%lu name=%s addr=0x%08lx len=%lu\r\n",
                  (unsigned long)(s_region_index + 1U),
                  (unsigned long)s_region_count,
                  region->name,
                  (unsigned long)region->addr,
                  (unsigned long)region->len);

    return usb_diag_send_frame_ex(USB_DIAG_V1_TYPE_EVENT,
                                  USB_DIAG_V1_OBJ_CRASH_DUMP,
                                  USB_DIAG_CRASH_META_SCHEMA_V1,
                                  USB_DIAG_V1_FLAG_NONE,
                                  U560_CRASHDUMP_SESSION_ID,
                                  ++s_diag_seq,
                                  payload,
                                  sizeof(meta) + name_len);
}

static int prvSendChunkAt(uint32_t offset,
                          const uint8_t *src,
                          uint16_t chunk_len,
                          uint32_t running_crc32)
{
    usb_diag_crash_chunk_v1_t chunk;
    uint8_t *payload = s_crashdump_tx_frame + USB_DIAG_V1_PAGE_HEADER_LEN;

    memset(&chunk, 0, sizeof(chunk));
    chunk.dump_id = s_dump_id;
    chunk.region_index = s_region_index;
    chunk.offset = offset;
    chunk.data_len = chunk_len;
    chunk.running_crc32 = running_crc32;
    memcpy(payload, &chunk, sizeof(chunk));
    memcpy(payload + sizeof(chunk), src, chunk_len);

    return usb_diag_send_frame_ex_inplace(USB_DIAG_V1_TYPE_EVENT,
                                          USB_DIAG_V1_OBJ_CRASH_DUMP,
                                          USB_DIAG_CRASH_CHUNK_SCHEMA_V1,
                                          USB_DIAG_V1_FLAG_NONE,
                                          U560_CRASHDUMP_SESSION_ID,
                                          ++s_diag_seq,
                                          s_crashdump_tx_frame,
                                          sizeof(chunk) + chunk_len);
}

static void prvBeginBlock(const u560_crashdump_region_entry_t *region)
{
    uint32_t remain = region->len - s_region_offset;

    prvResetBlockState();
    s_block_feedback_enabled = s_block_ack_enabled;
    s_block_start_offset = s_region_offset;
    s_block_len = (remain > U560_CRASHDUMP_BLOCK_SIZE) ? U560_CRASHDUMP_BLOCK_SIZE : remain;
    s_block_copy_left = s_block_len;
}

static int prvPrepareBlock(const u560_crashdump_region_entry_t *region)
{
    uint32_t len;

    /* Return to the outer USB poll between slices. Do not recurse into the
     * diagnostic service here: RX can request a new dump or reset USB. */
    if (s_block_copy_left != 0U)
    {
        uintptr_t src = region->addr + s_block_start_offset;
        uintptr_t dst = (uintptr_t)s_crashdump_block_snapshot;
        uint32_t offset = s_block_len - s_block_copy_left;

        len = (s_block_copy_left > U560_CRASHDUMP_PREPARE_SLICE) ?
              U560_CRASHDUMP_PREPARE_SLICE : s_block_copy_left;
        /* Preserve memmove ordering if a custom region overlaps storage. */
        if ((src < dst) && ((dst - src) < s_block_len))
        {
            offset = s_block_copy_left - len;
        }
        memmove(s_crashdump_block_snapshot + offset, (const void *)(src + offset), len);
        s_block_copy_left -= len;
        return 1;
    }
    if (s_block_crc_offset < s_block_len)
    {
        len = s_block_len - s_block_crc_offset;
        if (len > U560_CRASHDUMP_PREPARE_SLICE) len = U560_CRASHDUMP_PREPARE_SLICE;
        s_block_crc32 = usb_diag_crc32(s_crashdump_block_snapshot + s_block_crc_offset,
                                      len, s_block_crc32);
        s_block_crc_offset += len;
        return 1;
    }
    return 0;
}

static int prvSendNextBlockChunk(void)
{
    uint32_t block_end = s_block_start_offset + s_block_len;
    uint32_t remain = block_end - s_region_offset;
    uint32_t chunk_index = s_block_chunk_count;
    uint16_t chunk_len;
    uint32_t chunk_crc32;
    const uint8_t *src;
    int rc;

    if ((remain == 0U) || (chunk_index >= U560_CRASHDUMP_BLOCK_MAX_CHUNKS))
    {
        return -1;
    }

    chunk_len = (uint16_t)((remain > U560_CRASHDUMP_CHUNK_DATA_MAX) ?
                           U560_CRASHDUMP_CHUNK_DATA_MAX : remain);
    src = s_crashdump_block_snapshot + (s_region_offset - s_block_start_offset);
    chunk_crc32 = usb_diag_crc32(src, chunk_len, s_region_crc32);
    rc = prvSendChunkAt(s_region_offset, src, chunk_len, chunk_crc32);
    if (rc != 0)
    {
        return rc;
    }

    s_block_chunk_offset[chunk_index] = s_region_offset;
    s_block_chunk_len[chunk_index] = chunk_len;
    s_block_chunk_running_crc32[chunk_index] = chunk_crc32;
    s_block_expected_mask |= 1U << chunk_index;
    s_block_chunk_count++;
    s_region_crc32 = chunk_crc32;
    s_region_offset += chunk_len;
    s_sent_bytes += chunk_len;
    if ((s_sent_bytes == s_total_bytes) ||
        ((s_sent_bytes - s_last_log_sent_bytes) >= U560_CRASHDUMP_LOG_STRIDE))
    {
        s_last_log_sent_bytes = s_sent_bytes;
        prvWriteLinef("crash dump: progress %lu/%lu bytes\r\n",
                      (unsigned long)s_sent_bytes,
                      (unsigned long)s_total_bytes);
    }

    /* The generic counter remains alive in fatal polling mode, unlike the
     * FreeRTOS tick. Give the PC reader a bounded 500 us interval per frame. */
    usleep(U560_CRASHDUMP_INTER_CHUNK_DELAY_US);
    return 0;
}

static int prvResendRequestedBlockChunk(void)
{
    uint32_t chunk_index;
    uint32_t bit = 1U;
    int rc;

    for (chunk_index = 0U; chunk_index < s_block_chunk_count; chunk_index++, bit <<= 1U)
    {
        if ((s_block_retry_mask & bit) == 0U)
        {
            continue;
        }

        rc = prvSendChunkAt(s_block_chunk_offset[chunk_index],
                            s_crashdump_block_snapshot +
                                (s_block_chunk_offset[chunk_index] - s_block_start_offset),
                            s_block_chunk_len[chunk_index],
                            s_block_chunk_running_crc32[chunk_index]);
        if (rc != 0)
        {
            return rc;
        }
        s_block_retry_mask &= ~bit;
        usleep(U560_CRASHDUMP_INTER_CHUNK_DELAY_US);
        return 0;
    }

    return -1;
}

static int prvSendBlockFrame(void)
{
    usb_diag_crash_block_v1_t block;

    memset(&block, 0, sizeof(block));
    block.dump_id = s_dump_id;
    block.region_index = s_region_index;
    block.block_offset = s_block_start_offset;
    block.block_len = s_block_len;
    block.block_crc32 = s_block_crc32;

    return usb_diag_send_frame_ex(USB_DIAG_V1_TYPE_EVENT,
                                  USB_DIAG_V1_OBJ_CRASH_DUMP,
                                  USB_DIAG_CRASH_BLOCK_SCHEMA_V1,
                                  USB_DIAG_V1_FLAG_NEED_ACK,
                                  U560_CRASHDUMP_SESSION_ID,
                                  ++s_diag_seq,
                                  &block,
                                  sizeof(block));
}

static int prvSendDoneFrame(const u560_crashdump_region_entry_t *region)
{
    usb_diag_crash_done_v1_t done;

    memset(&done, 0, sizeof(done));
    done.dump_id = s_dump_id;
    done.region_index = s_region_index;
    done.region_len = region->len;
    done.region_crc32 = s_region_crc32;
    done.total_bytes = s_total_bytes;
    done.sent_bytes = s_sent_bytes;

    prvWriteLinef("crash dump: region done %s crc=0x%08lx\r\n",
                  region->name,
                  (unsigned long)s_region_crc32);

    return usb_diag_send_frame_ex(USB_DIAG_V1_TYPE_EVENT,
                                  USB_DIAG_V1_OBJ_CRASH_DUMP,
                                  USB_DIAG_CRASH_DONE_SCHEMA_V1,
                                  USB_DIAG_V1_FLAG_NONE,
                                  U560_CRASHDUMP_SESSION_ID,
                                  ++s_diag_seq,
                                  &done,
                                  sizeof(done));
}
#endif

void u560_crashdump_init(const u560_crashdump_region_t *regions, uint32_t count)
{
    uint32_t i;

    memset(s_regions, 0, sizeof(s_regions));
    s_region_count = 0U;
    s_static_region_count = 0U;
    s_usb_crash_poll_enabled = 0U;
    if ((regions == NULL) || (count == 0U))
    {
        return;
    }

    if (count > U560_CRASHDUMP_MAX_REGIONS)
    {
        count = U560_CRASHDUMP_MAX_REGIONS;
    }

    for (i = 0U; i < count; i++)
    {
        size_t name_len;

        if ((regions[i].addr == NULL) || (regions[i].len == 0U))
        {
            continue;
        }

        s_regions[s_region_count].addr = (uintptr_t)regions[i].addr;
        s_regions[s_region_count].len = regions[i].len;
        s_regions[s_region_count].flags = regions[i].flags;
        if (regions[i].name != NULL)
        {
            name_len = strlen(regions[i].name);
            if (name_len > U560_CRASHDUMP_NAME_MAX)
            {
                name_len = U560_CRASHDUMP_NAME_MAX;
            }
            memcpy(s_regions[s_region_count].name, regions[i].name, name_len);
            s_regions[s_region_count].name[name_len] = '\0';
        }
        else
        {
            (void)snprintf(s_regions[s_region_count].name,
                           sizeof(s_regions[s_region_count].name),
                           "region_%lu",
                           (unsigned long)s_region_count);
        }
        s_region_count++;
    }
    s_static_region_count = s_region_count;
}

void u560_crashdump_prepare_runtime_regions(uint32_t current_sp,
                                            uint32_t replay_sp,
                                            uint32_t replay_fp)
{
    /* AP DRAM is already captured as one contiguous replay image. */
    (void)current_sp;
    (void)replay_sp;
    (void)replay_fp;
    s_region_count = s_static_region_count;
}

void u560_crashdump_notify_crash(uint32_t crash_kind)
{
    uint32_t auto_dump_allowed;

    if (s_crash_seen != 0U)
    {
        return;
    }

    auto_dump_allowed = 0U;
#if (ENABLE_U560_USB == 1)
    /* A configured USB device alone is not enough.  Only an ApDiag client
     * that completed the block-feedback handshake may hold fatal polling. */
    auto_dump_allowed = ((s_block_ack_enabled != 0U) &&
                         (UsbHandleInfo.xUsbInitState == USB_INIT_DONE)) ? 1U : 0U;
#endif
    s_usb_crash_poll_enabled = auto_dump_allowed;
    s_crash_seen = 1U;
    s_crash_kind = crash_kind;
    s_dump_requested = auto_dump_allowed;
    s_dump_active = 0U;
    s_status_requested = 1U;
    prvWriteLinef("crash dump: armed auto=%lu regions=%lu\r\n",
                  (unsigned long)auto_dump_allowed,
                  (unsigned long)s_region_count);
}

int u560_crashdump_usb_poll_enabled(void)
{
#if (ENABLE_U560_USB == 1)
    /* Keep servicing EP0 while a host reset temporarily unconfigures USB. */
    return (s_usb_crash_poll_enabled != 0U) ? 1 : 0;
#else
    return 0;
#endif
}

void u560_crashdump_request_redump(void)
{
    if (s_crash_seen == 0U)
    {
        return;
    }

    s_dump_requested = 1U;
    s_dump_active = 0U;
    s_status_requested = 1U;
}

void u560_crashdump_request_status_frame(void)
{
    if (s_crash_seen == 0U)
    {
        return;
    }

    s_status_requested = 1U;
}

void u560_crashdump_get_status(u560_crashdump_status_t *status)
{
    if (status == NULL)
    {
        return;
    }

    memset(status, 0, sizeof(*status));
    status->crash_seen = s_crash_seen;
    status->crash_kind = s_crash_kind;
    status->dump_requested = s_dump_requested;
    status->dump_active = s_dump_active;
    status->dump_id = s_dump_id;
    status->region_count = s_region_count;
    status->region_index = s_region_index;
    status->region_offset = s_region_offset;
    status->total_bytes = s_total_bytes;
    status->sent_bytes = s_sent_bytes;
}

#if (ENABLE_U560_USB == 1)
static int prvHandleBlockResponse(const usb_diag_crash_block_ack_v1_t *response,
                                  size_t len)
{
    uint32_t missing_mask;

    if ((response == NULL) || (len < sizeof(*response)))
    {
        return -1;
    }
    if ((s_dump_active == 0U) || (s_block_feedback_enabled == 0U) ||
        (s_block_waiting_ack == 0U) || (response->dump_id != s_dump_id) ||
        (response->region_index != s_region_index) ||
        (response->block_offset != s_block_start_offset))
    {
        return -2;
    }

    missing_mask = response->missing_chunk_mask;
    if (response->command == USB_DIAG_CRASH_CMD_BLOCK_ACK)
    {
        if (missing_mask != 0U)
        {
            return -3;
        }
        prvResetBlockState();
        return 0;
    }

    if (response->command != USB_DIAG_CRASH_CMD_BLOCK_NACK)
    {
        return -4;
    }
    if ((missing_mask == 0U) || ((missing_mask & ~s_block_expected_mask) != 0U))
    {
        return -5;
    }

    /* Re-send only affected chunks from the frozen block snapshot. */
    s_block_retry_mask = missing_mask;
    s_block_waiting_ack = 0U;
    return 0;
}
#endif

int u560_crashdump_handle_cmd_payload(const void *payload, size_t len)
{
#if (ENABLE_U560_USB != 1)
    (void)payload;
    (void)len;
    return -2;
#else
    const usb_diag_crash_cmd_v1_t *cmd = (const usb_diag_crash_cmd_v1_t *)payload;

    if ((payload == NULL) || (len < sizeof(*cmd)))
    {
        return -1;
    }

    switch (cmd->command)
    {
    case USB_DIAG_CRASH_CMD_REDUMP:
        u560_crashdump_request_redump();
        return 0;
    case USB_DIAG_CRASH_CMD_STATUS:
        u560_crashdump_request_status_frame();
        return 0;
    case USB_DIAG_CRASH_CMD_SET_FLOW_CONTROL:
        if (cmd->arg0 == 0U)
        {
            s_block_ack_enabled = 0U;
            return 0;
        }
        if ((cmd->arg0 != USB_DIAG_CRASH_FLOW_CONTROL_BLOCK_ACK) ||
            (cmd->arg1 != U560_CRASHDUMP_BLOCK_SIZE))
        {
            return -3;
        }
        s_block_ack_enabled = 1U;
        /* A PC that reconnects during the first block may enable feedback
         * after a few chunks are already out. Keep that block verifiable
         * instead of leaving its earlier chunks one-way. */
        if ((s_dump_active != 0U) && (s_block_len != 0U) &&
            (s_block_waiting_ack == 0U))
        {
            s_block_feedback_enabled = 1U;
        }
        return 0;
    case USB_DIAG_CRASH_CMD_BLOCK_ACK:
    case USB_DIAG_CRASH_CMD_BLOCK_NACK:
        return prvHandleBlockResponse((const usb_diag_crash_block_ack_v1_t *)payload, len);
    default:
        return -2;
    }
#endif
}

int u560_crashdump_poll_service(void)
{
#if (ENABLE_U560_USB != 1)
    return 0;
#else
    const u560_crashdump_region_entry_t *region;

    if (s_crash_seen == 0U)
    {
        return 0;
    }

    if (prvTransportReady() == 0)
    {
        return 0;
    }

    if (s_status_requested != 0U)
    {
        if (prvSendStatusFrame() == 0)
        {
            s_status_requested = 0U;
            return 1;
        }
        return 0;
    }

    if (s_dump_active == 0U)
    {
        if (s_dump_requested == 0U)
        {
            return 0;
        }

        prvStartDump();
        return 1;
    }

    region = prvCurrentRegion();
    if (region == NULL)
    {
        s_dump_active = 0U;
        s_status_requested = 1U;
        prvWriteLinef("crash dump: complete id=%lu total=%lu\r\n",
                      (unsigned long)s_dump_id,
                      (unsigned long)s_sent_bytes);
        return 1;
    }

    if (s_region_meta_sent == 0U)
    {
        if (prvSendMetaFrame(region) != 0)
        {
            return 0;
        }
        s_region_meta_sent = 1U;
        s_region_crc32 = 0U;
        prvResetBlockState();
        return 1;
    }

    if ((s_region_offset < region->len) || (s_block_len != 0U))
    {
        if (s_block_len == 0U)
        {
            prvBeginBlock(region);
        }
        if (prvPrepareBlock(region) != 0)
        {
            return 1;
        }

        if (s_block_waiting_ack != 0U)
        {
            /* Fatal polling deliberately pauses here until the host has
             * checked all chunks in this block. Re-announce periodically so
             * a lost or CRC-bad block event cannot stall the dump forever. */
            usleep(U560_CRASHDUMP_INTER_CHUNK_DELAY_US);
            s_block_ack_wait_us += U560_CRASHDUMP_INTER_CHUNK_DELAY_US;
            if (s_block_ack_wait_us >= U560_CRASHDUMP_BLOCK_ACK_RETRY_US)
            {
                if (prvSendBlockFrame() == 0)
                {
                    s_block_ack_wait_us = 0U;
                    return 1;
                }
            }
            return 0;
        }

        if (s_block_retry_mask != 0U)
        {
            return (prvResendRequestedBlockChunk() == 0) ? 1 : 0;
        }

        if (s_region_offset < (s_block_start_offset + s_block_len))
        {
            return (prvSendNextBlockChunk() == 0) ? 1 : 0;
        }

        if (s_block_feedback_enabled != 0U)
        {
            /* TX waits also poll RX. Publish this before sending so an ACK
             * received inside prvSendBlockFrame() can retire the block. */
            s_block_waiting_ack = 1U;
            s_block_ack_wait_us = 0U;
            if (prvSendBlockFrame() != 0)
            {
                /* Retry via the waiting-ACK path; never overwrite an ACK
                 * or NACK already handled by a nested USB poll. */
                return 0;
            }
            return 1;
        }

        prvResetBlockState();
        return 1;
    }

    if (prvSendDoneFrame(region) != 0)
    {
        return 0;
    }

    s_region_index++;
    s_region_offset = 0U;
    s_region_crc32 = 0U;
    s_region_meta_sent = 0U;
    prvResetBlockState();
    return 1;
#endif
}
