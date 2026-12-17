/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_tphone_store.h
Description : Shared LittleFS binary record store helper under /tphone/.
***************************************************************************/
#ifndef BW_TPHONE_STORE_H
#define BW_TPHONE_STORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint32_t next_id;
} bw_store_hdr_t;

int bw_tphone_store_load(const char *path, uint32_t magic, uint16_t version,
                         void *buf, size_t max_bytes, bw_store_hdr_t *hdr_out);
int bw_tphone_store_save(const char *path, const char *tmp_path,
                         const bw_store_hdr_t *hdr,
                         const void *payload, size_t payload_bytes);
void bw_tphone_store_get_lfs_stats(uint32_t *mounted, uint32_t *total_kb, uint32_t *used_kb);

#ifdef __cplusplus
}
#endif

#endif /* BW_TPHONE_STORE_H */
