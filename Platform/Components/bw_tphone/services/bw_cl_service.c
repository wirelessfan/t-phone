/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_cl_service.c
Description : LittleFS-backed Call Log ring buffer for U560 T-Phone.
***************************************************************************/

#include "bw_cl_service.h"
#include "bw_pb_service.h"
#include "bw_tphone_store.h"
#include "tphone_eventbus.h"
#include "basic_io.h"
#include <stdio.h>
#include <string.h>

#define BW_CL_MAGIC    0x4257434Cu /* "BWCL" */
#define BW_CL_VERSION  1u
#define BW_CL_PATH     "/tphone/cl.dat"
#define BW_CL_TMP_PATH "/tphone/cl.tmp"

static bw_cl_entry_t s_logs[BW_CL_MAX_ENTRIES];
static uint32_t      s_count   = 0u;
static uint32_t      s_next_id = 1u;
static uint8_t       s_inited  = 0u;

static void prvSave(void)
{
    bw_store_hdr_t hdr;
    hdr.magic   = BW_CL_MAGIC;
    hdr.version = BW_CL_VERSION;
    hdr.count   = (uint16_t)s_count;
    hdr.next_id = s_next_id;
    (void)bw_tphone_store_save(BW_CL_PATH, BW_CL_TMP_PATH, &hdr,
                               s_logs, (size_t)s_count * sizeof(bw_cl_entry_t));
}

void bw_cl_init(void)
{
    bw_store_hdr_t hdr;
    if (s_inited != 0u) {
        return;
    }
    s_inited = 1u;
    memset(s_logs, 0, sizeof(s_logs));
    if (bw_tphone_store_load(BW_CL_PATH, BW_CL_MAGIC, BW_CL_VERSION,
                             s_logs, sizeof(s_logs), &hdr) == 0 &&
        hdr.count <= BW_CL_MAX_ENTRIES) {
        s_count   = hdr.count;
        s_next_id = (hdr.next_id > 0u) ? hdr.next_id : (s_count + 1u);
        io_printf("[tphone_cl] loaded %lu call logs from LittleFS\r\n", (unsigned long)s_count);
    }
}

void bw_cl_add(bw_cl_type_t type, const char *number, uint32_t timestamp_s, uint32_t duration_s)
{
    bw_cl_entry_t entry;
    bw_pb_entry_t pb;
    uint32_t move_cnt;

    if (number == NULL || number[0] == '\0') {
        return;
    }

    memset(&entry, 0, sizeof(entry));
    entry.id          = s_next_id++;
    entry.type        = (uint8_t)type;
    entry.seen        = (type == BW_CL_MISSED) ? 0u : 1u;
    entry.timestamp_s = timestamp_s;
    entry.duration_s  = duration_s;
    strncpy(entry.number, number, sizeof(entry.number) - 1u);
    if (bw_pb_find_by_number(number, &pb) == 0) {
        snprintf(entry.name, sizeof(entry.name), "%s", pb.name);
    }

    move_cnt = (s_count >= BW_CL_MAX_ENTRIES) ? (BW_CL_MAX_ENTRIES - 1u) : s_count;
    if (move_cnt > 0u) {
        memmove(&s_logs[1], &s_logs[0], (size_t)move_cnt * sizeof(bw_cl_entry_t));
    }
    s_logs[0] = entry;
    if (s_count < BW_CL_MAX_ENTRIES) {
        s_count++;
    }

    prvSave();
    io_printf("[tphone_cl] add type=%u num=%s name=%s dur=%lus\r\n",
              (unsigned)entry.type, entry.number,
              entry.name[0] ? entry.name : "-", (unsigned long)entry.duration_s);
    tphone_eventbus_post(TPHONE_EVT_CL_CHANGED, entry.id, entry.number);
}

uint32_t bw_cl_count(bw_cl_type_t filter)
{
    uint32_t c = 0u;
    if (filter == BW_CL_FILTER_ALL) {
        return s_count;
    }
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_logs[i].type == (uint8_t)filter) {
            c++;
        }
    }
    return c;
}

int bw_cl_get(bw_cl_type_t filter, uint32_t idx, bw_cl_entry_t *out)
{
    uint32_t match = 0u;
    if (out == NULL) {
        return -1;
    }
    for (uint32_t i = 0u; i < s_count; i++) {
        if (filter == BW_CL_FILTER_ALL || s_logs[i].type == (uint8_t)filter) {
            if (match == idx) {
                *out = s_logs[i];
                return 0;
            }
            match++;
        }
    }
    return -1;
}

uint32_t bw_cl_unread_missed_count(void)
{
    uint32_t c = 0u;
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_logs[i].type == (uint8_t)BW_CL_MISSED && s_logs[i].seen == 0u) {
            c++;
        }
    }
    return c;
}

void bw_cl_mark_all_seen(void)
{
    uint8_t dirty = 0u;
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_logs[i].seen == 0u) {
            s_logs[i].seen = 1u;
            dirty = 1u;
        }
    }
    if (dirty != 0u) {
        prvSave();
        tphone_eventbus_post(TPHONE_EVT_CL_CHANGED, 0u, NULL);
    }
}

void bw_cl_clear(void)
{
    s_count = 0u;
    prvSave();
    tphone_eventbus_post(TPHONE_EVT_CL_CHANGED, 0u, NULL);
}
