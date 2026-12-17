/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_pb_service.c
Description : LittleFS-backed Phonebook service for U560 T-Phone.
***************************************************************************/

#include "bw_pb_service.h"
#include "bw_tphone_store.h"
#include "tphone_eventbus.h"
#include "basic_io.h"
#include <string.h>

#define BW_PB_MAGIC    0x42575042u /* "BWPB" */
#define BW_PB_VERSION  1u
#define BW_PB_PATH     "/tphone/pb.dat"
#define BW_PB_TMP_PATH "/tphone/pb.tmp"

static bw_pb_entry_t s_entries[BW_PB_MAX_ENTRIES];
static uint32_t      s_count   = 0u;
static uint32_t      s_next_id = 1u;
static uint8_t       s_inited  = 0u;

static void prvSave(void)
{
    bw_store_hdr_t hdr;
    hdr.magic   = BW_PB_MAGIC;
    hdr.version = BW_PB_VERSION;
    hdr.count   = (uint16_t)s_count;
    hdr.next_id = s_next_id;
    (void)bw_tphone_store_save(BW_PB_PATH, BW_PB_TMP_PATH, &hdr,
                               s_entries, (size_t)s_count * sizeof(bw_pb_entry_t));
}

static void prvAddInternal(const char *name, const char *number, uint8_t speed_dial,
                           uint32_t *out_id)
{
    bw_pb_entry_t *e;
    if (s_count >= BW_PB_MAX_ENTRIES || number == NULL || number[0] == '\0') {
        if (out_id != NULL) *out_id = 0u;
        return;
    }
    e = &s_entries[s_count++];
    memset(e, 0, sizeof(*e));
    e->id = s_next_id++;
    if (name != NULL && name[0] != '\0') {
        strncpy(e->name, name, sizeof(e->name) - 1u);
    } else {
        strncpy(e->name, number, sizeof(e->name) - 1u);
    }
    strncpy(e->number, number, sizeof(e->number) - 1u);
    e->speed_dial = (speed_dial <= 3u) ? speed_dial : 0u;
    if (out_id != NULL) *out_id = e->id;
}

void bw_pb_init(void)
{
    bw_store_hdr_t hdr;
    if (s_inited != 0u) {
        return;
    }
    s_inited = 1u;
    memset(s_entries, 0, sizeof(s_entries));
    if (bw_tphone_store_load(BW_PB_PATH, BW_PB_MAGIC, BW_PB_VERSION,
                             s_entries, sizeof(s_entries), &hdr) == 0 &&
        hdr.count <= BW_PB_MAX_ENTRIES) {
        s_count   = hdr.count;
        s_next_id = (hdr.next_id > 0u) ? hdr.next_id : (s_count + 1u);
        io_printf("[tphone_pb] loaded %lu contacts from LittleFS\r\n", (unsigned long)s_count);
        return;
    }

    /* Seed initial contacts (all CJK characters verified present in simsun_16_cjk) */
    s_count   = 0u;
    s_next_id = 1u;
    prvAddInternal("\xe5\xae\xa2\xe6\x9c\x8d\xe4\xb8\xad\xe5\xbf\x83", "10086",       0u, NULL); /* 客服中心 */
    prvAddInternal("\xe6\x9e\x97\xe5\x85\x88\xe7\x94\x9f",             "13800138000", 1u, NULL); /* 林先生   */
    prvAddInternal("\xe5\x91\xa8\xe5\xb7\xa5",                         "13912345678", 2u, NULL); /* 周工     */
    prvAddInternal("\xe5\x85\xac\xe5\x8f\xb8\xe5\x89\x8d\xe5\x8f\xb0", "120",         3u, NULL); /* 公司前台 */
    prvSave();
    io_printf("[tphone_pb] seeded %lu default contacts\r\n", (unsigned long)s_count);
}

uint32_t bw_pb_count(void)
{
    return s_count;
}

int bw_pb_get(uint32_t idx, bw_pb_entry_t *out)
{
    if (idx >= s_count || out == NULL) {
        return -1;
    }
    *out = s_entries[idx];
    return 0;
}

int bw_pb_get_by_id(uint32_t id, bw_pb_entry_t *out)
{
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_entries[i].id == id) {
            if (out != NULL) *out = s_entries[i];
            return 0;
        }
    }
    return -1;
}

uint32_t bw_pb_add(const char *name, const char *number, uint8_t speed_dial)
{
    uint32_t id = 0u;
    prvAddInternal(name, number, speed_dial, &id);
    if (id != 0u) {
        prvSave();
        tphone_eventbus_post(TPHONE_EVT_PB_CHANGED, id, number);
    }
    return id;
}

int bw_pb_update(uint32_t id, const char *name, const char *number, uint8_t speed_dial)
{
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_entries[i].id == id) {
            if (name != NULL && name[0] != '\0') {
                memset(s_entries[i].name, 0, sizeof(s_entries[i].name));
                strncpy(s_entries[i].name, name, sizeof(s_entries[i].name) - 1u);
            }
            if (number != NULL && number[0] != '\0') {
                memset(s_entries[i].number, 0, sizeof(s_entries[i].number));
                strncpy(s_entries[i].number, number, sizeof(s_entries[i].number) - 1u);
            }
            s_entries[i].speed_dial = (speed_dial <= 3u) ? speed_dial : 0u;
            prvSave();
            tphone_eventbus_post(TPHONE_EVT_PB_CHANGED, id, s_entries[i].number);
            return 0;
        }
    }
    return -1;
}

int bw_pb_delete(uint32_t id)
{
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_entries[i].id == id) {
            for (uint32_t j = i; j + 1u < s_count; j++) {
                s_entries[j] = s_entries[j + 1u];
            }
            s_count--;
            prvSave();
            tphone_eventbus_post(TPHONE_EVT_PB_CHANGED, id, NULL);
            return 0;
        }
    }
    return -1;
}

int bw_pb_find_by_number(const char *number, bw_pb_entry_t *out)
{
    size_t nlen;
    if (number == NULL || number[0] == '\0') {
        return -1;
    }
    nlen = strlen(number);
    for (uint32_t i = 0u; i < s_count; i++) {
        if (strcmp(s_entries[i].number, number) == 0) {
            if (out != NULL) *out = s_entries[i];
            return 0;
        }
    }
    /* Fallback: trailing >= 7 digit match (handles +86 prefix) */
    if (nlen >= 7u) {
        const char *nsuf = number + (nlen - 7u);
        for (uint32_t i = 0u; i < s_count; i++) {
            size_t elen = strlen(s_entries[i].number);
            if (elen >= 7u && strcmp(s_entries[i].number + (elen - 7u), nsuf) == 0) {
                if (out != NULL) *out = s_entries[i];
                return 0;
            }
        }
    }
    return -1;
}

int bw_pb_find_by_speed_dial(uint8_t slot, bw_pb_entry_t *out)
{
    if (slot < 1u || slot > 3u) {
        return -1;
    }
    for (uint32_t i = 0u; i < s_count; i++) {
        if (s_entries[i].speed_dial == slot) {
            if (out != NULL) *out = s_entries[i];
            return 0;
        }
    }
    return -1;
}
