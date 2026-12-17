/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_tphone_store.c
Description : Shared LittleFS atomic load/save helper for T-Phone services.
***************************************************************************/

#include "bw_tphone_store.h"
#include "nand_lfs_port.h"
#include <string.h>

#define BW_TPHONE_DIR "/tphone"

static void prvEnsureDir(void)
{
    if (!g_lfs_data_mounted) {
        return;
    }
    (void)lfs_mkdir(&g_lfs_data, BW_TPHONE_DIR);
}

int bw_tphone_store_load(const char *path, uint32_t magic, uint16_t version,
                         void *buf, size_t max_bytes, bw_store_hdr_t *hdr_out)
{
    lfs_file_t f;
    bw_store_hdr_t hdr;
    lfs_ssize_t n;

    if (!g_lfs_data_mounted || path == NULL || hdr_out == NULL) {
        return -1;
    }
    if (lfs_file_open(&g_lfs_data, &f, path, LFS_O_RDONLY) != LFS_ERR_OK) {
        return -1;
    }
    n = lfs_file_read(&g_lfs_data, &f, &hdr, (lfs_size_t)sizeof(hdr));
    if (n != (lfs_ssize_t)sizeof(hdr) || hdr.magic != magic || hdr.version != version) {
        (void)lfs_file_close(&g_lfs_data, &f);
        return -1;
    }
    if (buf != NULL && max_bytes > 0u) {
        n = lfs_file_read(&g_lfs_data, &f, buf, (lfs_size_t)max_bytes);
        if (n < 0) {
            (void)lfs_file_close(&g_lfs_data, &f);
            return -1;
        }
    }
    (void)lfs_file_close(&g_lfs_data, &f);
    *hdr_out = hdr;
    return 0;
}

int bw_tphone_store_save(const char *path, const char *tmp_path,
                         const bw_store_hdr_t *hdr,
                         const void *payload, size_t payload_bytes)
{
    lfs_file_t f;
    lfs_ssize_t n;

    if (!g_lfs_data_mounted || path == NULL || tmp_path == NULL || hdr == NULL) {
        return -1;
    }
    prvEnsureDir();
    if (lfs_file_open(&g_lfs_data, &f, tmp_path,
                      LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) != LFS_ERR_OK) {
        return -1;
    }
    n = lfs_file_write(&g_lfs_data, &f, hdr, (lfs_size_t)sizeof(*hdr));
    if (n != (lfs_ssize_t)sizeof(*hdr)) {
        (void)lfs_file_close(&g_lfs_data, &f);
        (void)lfs_remove(&g_lfs_data, tmp_path);
        return -1;
    }
    if (payload != NULL && payload_bytes > 0u) {
        n = lfs_file_write(&g_lfs_data, &f, payload, (lfs_size_t)payload_bytes);
        if (n != (lfs_ssize_t)payload_bytes) {
            (void)lfs_file_close(&g_lfs_data, &f);
            (void)lfs_remove(&g_lfs_data, tmp_path);
            return -1;
        }
    }
    (void)lfs_file_close(&g_lfs_data, &f);
    if (lfs_rename(&g_lfs_data, tmp_path, path) != LFS_ERR_OK) {
        (void)lfs_remove(&g_lfs_data, tmp_path);
        return -1;
    }
    return 0;
}

void bw_tphone_store_get_lfs_stats(uint32_t *mounted, uint32_t *total_kb, uint32_t *used_kb)
{
    if (mounted != NULL) {
        *mounted = g_lfs_data_mounted ? 1u : 0u;
    }
    if (!g_lfs_data_mounted) {
        if (total_kb != NULL) *total_kb = 0u;
        if (used_kb != NULL) *used_kb = 0u;
        return;
    }
    size_t total = nand_lfs_partition_total_bytes(&g_lfs_data);
    size_t blk_sz = nand_lfs_partition_block_size(&g_lfs_data);
    lfs_ssize_t used_blks = lfs_fs_size(&g_lfs_data);
    if (total_kb != NULL) {
        *total_kb = (uint32_t)(total / 1024u);
    }
    if (used_kb != NULL) {
        *used_kb = (used_blks >= 0) ? (uint32_t)(((size_t)used_blks * blk_sz) / 1024u) : 0u;
    }
}
