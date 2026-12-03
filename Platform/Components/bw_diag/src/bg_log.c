/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bg_log.c
Description : Background log buffering.
History:
***************************************************************************/

#include "bg_log.h"

#if (U560_BG_LOG_ACTIVE == 1)

#include "FreeRTOS.h"
#include "task.h"

typedef char bg_log_header_size_check[(sizeof(bg_log_header_t) == BG_LOG_HEADER_BYTES) ? 1 : -1];
typedef char bg_log_record_size_check[(sizeof(bg_log_record_t) == BG_LOG_RECORD_BYTES) ? 1 : -1];
typedef char bg_log_region_size_check[(sizeof(bg_log_region_t) == BG_LOG_TOTAL_BYTES) ? 1 : -1];

volatile bg_log_region_t g_bg_log_region
    __attribute__((section(".rtt_uncached.bg_log"), aligned(64)));

static uint32_t s_bg_log_ready;
static uint32_t s_bg_log_write_index;
static uint32_t s_bg_log_wrap_count;

static void bg_log_dmb(void)
{
    __asm volatile("dmb sy" ::: "memory");
}

static void bg_log_reset_nolock(void)
{
    uint32_t i;
    uint32_t init_count = 1u;

    s_bg_log_ready = 0u;
    s_bg_log_write_index = 0u;
    s_bg_log_wrap_count = 0u;

    if ((g_bg_log_region.header.magic == BG_LOG_MAGIC) &&
        (g_bg_log_region.header.version == BG_LOG_VERSION))
    {
        init_count = g_bg_log_region.header.init_count + 1u;
    }

    g_bg_log_region.header.magic = 0u;

    for (i = 0u; i < BG_LOG_CAPACITY; i++)
    {
        g_bg_log_region.records[i].event_id = 0u;
        g_bg_log_region.records[i].p0 = 0u;
        g_bg_log_region.records[i].p1 = 0u;
        g_bg_log_region.records[i].p2 = 0u;
    }

    g_bg_log_region.header.version = (uint16_t)BG_LOG_VERSION;
    g_bg_log_region.header.header_size = (uint16_t)BG_LOG_HEADER_BYTES;
    g_bg_log_region.header.record_size = (uint16_t)BG_LOG_RECORD_BYTES;
    g_bg_log_region.header.capacity = (uint16_t)BG_LOG_CAPACITY;
    g_bg_log_region.header.total_bytes = BG_LOG_TOTAL_BYTES;
    g_bg_log_region.header.write_index = 0u;
    g_bg_log_region.header.wrap_count = 0u;
    g_bg_log_region.header.init_count = init_count;
    g_bg_log_region.header.dropped = 0u;
    g_bg_log_region.header.flags = 0u;
    g_bg_log_region.header.base_addr = (uint32_t)BG_LOG_BASE_ADDR;

    for (i = 0u; i < (sizeof(g_bg_log_region.header.reserved) /
                      sizeof(g_bg_log_region.header.reserved[0])); i++)
    {
        g_bg_log_region.header.reserved[i] = 0u;
    }

    bg_log_dmb();
    g_bg_log_region.header.magic = BG_LOG_MAGIC;
    s_bg_log_ready = 1u;
}

static void bg_log_init_if_needed_nolock(void)
{
    if (s_bg_log_ready == 0u)
    {
        bg_log_reset_nolock();
    }
}

void bg_log_init(void)
{
    bg_log_reset();
    bg_log_put(BG_LOG_EVT_INIT,
               (uint16_t)BG_LOG_CAPACITY,
               (uint16_t)BG_LOG_TOTAL_BYTES,
               (uint16_t)BG_LOG_BASE_ADDR);
}

void bg_log_reset(void)
{
    UBaseType_t saved_mask = taskENTER_CRITICAL_FROM_ISR();
    bg_log_reset_nolock();
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

void bg_log_put_nolock(uint16_t event_id, uint16_t p0, uint16_t p1, uint16_t p2)
{
    uint32_t write_index;
    uint32_t next_index;
    uint32_t slot;
    volatile bg_log_record_t *record;

    bg_log_init_if_needed_nolock();

    write_index = s_bg_log_write_index;
    slot = write_index & BG_LOG_INDEX_MASK;
    record = &g_bg_log_region.records[slot];

    record->event_id = event_id;
    record->p0 = p0;
    record->p1 = p1;
    record->p2 = p2;
    bg_log_dmb();

    next_index = write_index + 1u;
    s_bg_log_write_index = next_index;
    if ((next_index & BG_LOG_INDEX_MASK) == 0u)
    {
        s_bg_log_wrap_count++;
        g_bg_log_region.header.wrap_count = s_bg_log_wrap_count;
    }
    g_bg_log_region.header.write_index = next_index;
}

void bg_log_put(uint16_t event_id, uint16_t p0, uint16_t p1, uint16_t p2)
{
    UBaseType_t saved_mask = taskENTER_CRITICAL_FROM_ISR();
    bg_log_put_nolock(event_id, p0, p1, p2);
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

void bg_log_time_nolock(uint16_t event_id, uint16_t tag)
{
    uint32_t tick = (uint32_t)xTaskGetTickCountFromISR();

    bg_log_put_nolock(event_id,
                      (uint16_t)(tick & 0xFFFFu),
                      (uint16_t)((tick >> 16) & 0xFFFFu),
                      tag);
}

void bg_log_time(uint16_t event_id, uint16_t tag)
{
    UBaseType_t saved_mask = taskENTER_CRITICAL_FROM_ISR();
    bg_log_time_nolock(event_id, tag);
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);
}

uintptr_t bg_log_base_addr(void)
{
    return (uintptr_t)&g_bg_log_region;
}

uint32_t bg_log_total_bytes(void)
{
    return BG_LOG_TOTAL_BYTES;
}

uint32_t bg_log_capacity(void)
{
    return BG_LOG_CAPACITY;
}

#endif /* U560_BG_LOG_ACTIVE */
