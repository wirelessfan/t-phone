/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_assert_store.c
Description : Persistent storage for CP assertion reports.
History:
***************************************************************************/

#include "u560_cp_assert_store.h"
#include "nand_lfs_port.h"
#include "basic_io.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define STORE_DIR "/cp_assert"
#define STAGE_DIR STORE_DIR "/pending"
static const char *const file_names[5] = {"ps.log", "phy.log", "ps_assert.txt", "phy_assert.txt", "logInfo.txt"};

static uint32_t record_id(const char *name)
{
    char *end;
    uint32_t id;
    size_t digits;
    if (strncmp(name, "a_", 2) != 0) return 0;
    id = (uint32_t)strtoul(name + 2, &end, 16);
    digits = (size_t)(end - (name + 2));
    /* Keep existing eight-digit directories in the same history. */
    return ((digits == 8u && !*end) ||
            (digits >= 4u && digits <= 8u && strcmp(end, ".txt") == 0)) ? id : 0;
}

#define STORE_SLOTS U560_CP_ASSERT_SLOTS
#define SEQUENCE_ATTR U560_CP_SEQUENCE_ATTR
#define STORE_FILES 5u


static void slot_path(char *path, size_t size, uint32_t sequence)
{
    snprintf(path, size, STORE_DIR "/%lu", (unsigned long)((sequence - 1u) % STORE_SLOTS));
}

static int read_sequence(const char *path, uint32_t *sequence)
{
    int ret = lfs_getattr(&g_lfs_data, path, SEQUENCE_ATTR, sequence, sizeof(*sequence));
    if (ret == LFS_ERR_NOENT) { *sequence = 0u; return 0; }
    if (ret < 0) return ret;
    return (ret == sizeof(*sequence) && *sequence != 0u) ? 0 : LFS_ERR_CORRUPT;
}

static int scan_records(uint32_t *newest, uint32_t slots[STORE_SLOTS])
{
    int error = 0;
    *newest = 0u;
    for (unsigned slot = 0u; slot < STORE_SLOTS; ++slot) {
        uint32_t sequence = 0;
        char path[32];
        int ret;
        snprintf(path, sizeof(path), STORE_DIR "/%u", slot);
        ret = read_sequence(path, &sequence);
        if (ret < 0 || (sequence && (sequence - 1u) % STORE_SLOTS != slot))
        {
            error = ret < 0 ? ret : LFS_ERR_CORRUPT;
            continue;
        }
        if (slots != NULL) slots[slot] = sequence;
        if (sequence > *newest) *newest = sequence;
    }
    return error;
}

/* These directories contain files only; never recurse into unrelated paths. */
static int remove_record(const char *path)
{
    lfs_dir_t dir;
    struct lfs_info info;
    char child[320];
    int ret = lfs_dir_open(&g_lfs_data, &dir, path);
    if (ret == LFS_ERR_NOENT) return 0;
    if (ret < 0) return ret;
    while ((ret = lfs_dir_read(&g_lfs_data, &dir, &info)) > 0) {
        if (info.type != LFS_TYPE_REG) continue;
        snprintf(child, sizeof(child), "%s/%s", path, info.name);
        ret = lfs_remove(&g_lfs_data, child);
        if (ret < 0) break;
        /* Restart after mutation so no directory entry can be skipped. */
        ret = lfs_dir_rewind(&g_lfs_data, &dir);
        if (ret < 0) break;
    }
    (void)lfs_dir_close(&g_lfs_data, &dir);
    return ret < 0 ? ret : lfs_remove(&g_lfs_data, path);
}

static int write_file(const char *path, const void *data, uint32_t size)
{
    lfs_file_t file = {0};
    lfs_ssize_t written;
    int close_ret;
    int ret = lfs_file_open(&g_lfs_data, &file, path, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);
    if (ret < 0) return ret;
    written = lfs_file_write(&g_lfs_data, &file, data, size);
    ret = (written == (lfs_ssize_t)size) ? 0 : (written < 0 ? (int)written : LFS_ERR_IO);
    close_ret = lfs_file_close(&g_lfs_data, &file);
    return ret ? ret : close_ret;
}

/* Upgrade the previous monotonic names without discarding the retained logs.
 * On restart, retry the same migration; newer ring slots always win. */
static int migrate_records(void)
{
    lfs_dir_t dir;
    struct lfs_info info;
    int ret = lfs_dir_open(&g_lfs_data, &dir, STORE_DIR);
    if (ret < 0) return ret;
    while ((ret = lfs_dir_read(&g_lfs_data, &dir, &info)) > 0) {
        uint32_t sequence, existing;
        char old_path[48], path[80];
        static const char legacy_info[] =
            "AP_version=unknown (legacy capture)\nCP_version=unknown (legacy capture)\n";
        if (info.type != LFS_TYPE_DIR || !(sequence = record_id(info.name))) continue;
        snprintf(old_path, sizeof(old_path), STORE_DIR "/%.14s", info.name);
        slot_path(path, sizeof(path), sequence);
        ret = read_sequence(path, &existing);
        if (ret < 0) break;
        if (existing < sequence) {
            snprintf(path, sizeof(path), "%s/logInfo.txt", old_path);
            ret = lfs_stat(&g_lfs_data, path, &info);
            if (ret == LFS_ERR_NOENT) ret = write_file(path, legacy_info, sizeof(legacy_info) - 1u);
            if (ret < 0) break;
            ret = lfs_setattr(&g_lfs_data, old_path, SEQUENCE_ATTR, &sequence, sizeof(sequence));
            if (ret < 0) break;
            slot_path(path, sizeof(path), sequence);
            ret = remove_record(path);
            if (ret < 0) break;
            ret = lfs_rename(&g_lfs_data, old_path, path);
        } else {
            ret = remove_record(old_path);
        }
        if (ret < 0) break;
        ret = lfs_dir_rewind(&g_lfs_data, &dir);
        if (ret < 0) break;
    }
    {
        int close_ret = lfs_dir_close(&g_lfs_data, &dir);
        return ret < 0 ? ret : close_ret;
    }
}

static int same_record(uint32_t sequence, const u560_cp_assert_file_t files[5])
{
    unsigned i;
    char path[80];
    uint8_t buf[256];
    for (i = 0; i < 4u; ++i) {
        lfs_file_t file;
        uint32_t offset = 0;
        int equal = 1;
        snprintf(path, sizeof(path), STORE_DIR "/%lu/%s",
                 (unsigned long)((sequence - 1u) % STORE_SLOTS), file_names[i]);
        memset(&file, 0, sizeof(file));
        if (lfs_file_open(&g_lfs_data, &file, path, LFS_O_RDONLY) < 0) return 0;
        if (lfs_file_size(&g_lfs_data, &file) != (lfs_soff_t)files[i].size) equal = 0;
        while (equal && offset < files[i].size) {
            uint32_t len = files[i].size - offset;
            if (len > sizeof(buf)) len = sizeof(buf);
            if (lfs_file_read(&g_lfs_data, &file, buf, len) != (lfs_ssize_t)len ||
                memcmp(buf, (const uint8_t *)files[i].data + offset, len) != 0) equal = 0;
            offset += len;
        }
        if (lfs_file_close(&g_lfs_data, &file) < 0) equal = 0;
        if (!equal) return 0;
    }
    return 1;
}

static int read_history(uint32_t *newest)
{
    *newest = 0;
    int ret = migrate_records();
    if (ret == LFS_ERR_NOENT) {
        *newest = 0;
        return 0;
    }
    return ret < 0 ? ret : scan_records(newest, NULL);
}


void u560_cp_assert_store_report(void)
{
    uint32_t newest;
    if (!g_lfs_data_mounted) return;
    if (read_history(&newest) == 0 && newest) {
        io_printf("CP assert history: latest slot=%lu sequence=%lu (4 rotating slots)\r\n",
                  (unsigned long)((newest - 1u) % STORE_SLOTS), (unsigned long)newest);
    }
}

static int store_record(const u560_cp_assert_file_t files[5], int deduplicate_retained)
{
    uint32_t newest, sequence;
    uint32_t slots[STORE_SLOTS];
    unsigned i;
    char path[80];
    int ret;
    if (!g_lfs_data_mounted) return LFS_ERR_IO;
    if (!files) return LFS_ERR_INVAL;
    for (i = 0u; i < STORE_FILES; ++i) {
        if ((files[i].size && !files[i].data) || (i == 4u && !files[i].size)) return LFS_ERR_INVAL;
    }
    ret = lfs_mkdir(&g_lfs_data, STORE_DIR);
    if (ret < 0 && ret != LFS_ERR_EXIST) return ret;
    ret = migrate_records();
    if (ret < 0) return ret;
    ret = scan_records(&newest, slots);
    if (ret < 0) return ret;
    /* Only startup polling may identify an already persisted retained dump
     * by content. New CP events must never be dropped by content equality. */
    if (deduplicate_retained && newest && same_record(newest, files)) return 0;
    if (newest == UINT32_MAX) return LFS_ERR_NOSPC;
    sequence = newest + 1u;
    ret = remove_record(STAGE_DIR);
    if (ret < 0) return ret;
    ret = lfs_mkdir(&g_lfs_data, STAGE_DIR);
    if (ret < 0) return ret;
    for (i = 0u; i < STORE_FILES; ++i) {
        snprintf(path, sizeof(path), STAGE_DIR "/%s", file_names[i]);
        ret = write_file(path, files[i].data, files[i].size);
        if (ret < 0) break;
    }
    if (!ret) ret = lfs_setattr(&g_lfs_data, STAGE_DIR, SEQUENCE_ATTR, &sequence, sizeof(sequence));
    if (ret < 0) { (void)remove_record(STAGE_DIR); return ret; }
    /* Only evict the destination after all five files and the persistent
     * sequence are synced. If interrupted during eviction, the other three
     * committed groups remain available; the next attempt reuses this slot. */
    slot_path(path, sizeof(path), sequence);
    ret = remove_record(path);
    if (ret < 0) return ret;
    ret = lfs_rename(&g_lfs_data, STAGE_DIR, path);
    if (ret < 0) return ret;
    io_printf("CP assert saved: /data%s\r\n", path);
    return 0;
}

int u560_cp_assert_store(const u560_cp_assert_file_t files[5], int deduplicate_retained)
{
    int ret = store_record(files, deduplicate_retained);
    return ret;
}
