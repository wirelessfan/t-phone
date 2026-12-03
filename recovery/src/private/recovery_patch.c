/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_patch.c
Description : Application of binary firmware patches.
History:
***************************************************************************/

#include "recovery_patch.h"
#include "recovery_ota.h"

#include "bzip2/bzlib.h"

#include <string.h>

#define BSDIFF_CTRL_SIZE     24U
#define BSDIFF_CTRL_MAX_SIZE (2U * 1024U * 1024U)
#define BZIP2_WORK_SIZE      (4U * 1024U * 1024U)

typedef struct
{
    uint8_t *base;
    uint32_t size;
    uint32_t used;
} bzip2_arena_t;

static uint8_t s_bsdiff_ctrl_buf[BSDIFF_CTRL_MAX_SIZE] __attribute__((aligned(64), section(".recovery_work")));
static uint8_t s_bsdiff_diff_buf[RECOVERY_MAX_IMAGE_SIZE] __attribute__((aligned(64), section(".recovery_work")));
static uint8_t s_bsdiff_extra_buf[RECOVERY_MAX_IMAGE_SIZE] __attribute__((aligned(64), section(".recovery_work")));
static uint8_t s_bzip2_work_buf[BZIP2_WORK_SIZE] __attribute__((aligned(64), section(".recovery_work")));

static int64_t load_bsdiff_i64(const uint8_t *p)
{
    uint64_t v = (uint64_t)(p[7] & 0x7FU);
    int i;

    for (i = 6; i >= 0; i--) {
        v = (v << 8) | p[i];
    }

    return (p[7] & 0x80U) ? -(int64_t)v : (int64_t)v;
}

static void *bzip2_alloc(void *opaque, int items, int size)
{
    bzip2_arena_t *arena = (bzip2_arena_t *)opaque;
    uint32_t bytes;
    uint32_t aligned;
    void *ptr;

    if ((arena == 0) || (items <= 0) || (size <= 0) ||
        ((uint32_t)items > (0xFFFFFFFFU / (uint32_t)size))) {
        return 0;
    }

    bytes = (uint32_t)items * (uint32_t)size;
    aligned = (arena->used + 7U) & ~7U;
    if ((aligned > arena->size) || (bytes > (arena->size - aligned))) {
        return 0;
    }

    ptr = arena->base + aligned;
    arena->used = aligned + bytes;
    return ptr;
}

static void bzip2_free(void *opaque, void *addr)
{
    (void)opaque;
    (void)addr;
}

static int bzip2_decompress_block(const uint8_t *src, uint32_t src_len,
                                  uint8_t *dst, uint32_t dst_cap,
                                  uint32_t *dst_len)
{
    bz_stream strm;
    bzip2_arena_t arena;
    int ret;

    if ((src == 0) || (dst == 0) || (dst_len == 0)) {
        return -1;
    }

    memset(&strm, 0, sizeof(strm));
    arena.base = s_bzip2_work_buf;
    arena.size = sizeof(s_bzip2_work_buf);
    arena.used = 0U;

    strm.bzalloc = bzip2_alloc;
    strm.bzfree = bzip2_free;
    strm.opaque = &arena;
    ret = BZ2_bzDecompressInit(&strm, 0, 1);
    if (ret != BZ_OK) {
        return -1;
    }

    strm.next_in = (char *)src;
    strm.avail_in = src_len;
    strm.next_out = (char *)dst;
    strm.avail_out = dst_cap;

    do {
        unsigned int prev_in = strm.avail_in;
        unsigned int prev_out = strm.avail_out;

        ret = BZ2_bzDecompress(&strm);
        if ((ret == BZ_OK) && (strm.avail_out == 0U)) {
            ret = BZ_OUTBUFF_FULL;
        }
        if ((ret == BZ_OK) && (strm.avail_in == prev_in) &&
            (strm.avail_out == prev_out)) {
            ret = BZ_DATA_ERROR;
        }
    } while (ret == BZ_OK);

    if (ret == BZ_STREAM_END) {
        *dst_len = dst_cap - strm.avail_out;
        ret = 0;
    } else {
        ret = -1;
    }

    (void)BZ2_bzDecompressEnd(&strm);
    return ret;
}

static int copy_old_range(uint8_t *dst, uint32_t len, int64_t old_pos,
                          uint32_t old_size,
                          recovery_patch_read_old_t read_old,
                          void *ctx)
{
    uint32_t done = 0U;

    while (done < len) {
        uint32_t chunk;
        int64_t pos = old_pos + (int64_t)done;

        if ((pos < 0) || (pos >= (int64_t)old_size)) {
            dst[done++] = 0U;
            continue;
        }

        chunk = len - done;
        if (chunk > (old_size - (uint32_t)pos)) {
            chunk = old_size - (uint32_t)pos;
        }
        if (read_old((uint32_t)pos, dst + done, chunk, ctx) != 0) {
            return -1;
        }
        done += chunk;
    }

    return 0;
}

int recovery_patch_apply(const uint8_t *patch, uint32_t patch_len,
                         uint8_t *out, uint32_t out_cap,
                         uint32_t *out_len,
                         uint32_t old_size,
                         recovery_patch_read_old_t read_old,
                         void *ctx)
{
    const uint8_t *ctrl_src;
    const uint8_t *diff_src;
    const uint8_t *extra_src;
    int64_t ctrl_len;
    int64_t diff_len;
    int64_t new_size;
    int64_t ctrl_pos = 0;
    int64_t diff_pos = 0;
    int64_t extra_pos = 0;
    int64_t old_pos = 0;
    uint32_t ctrl_plain_len = 0U;
    uint32_t diff_plain_len = 0U;
    uint32_t extra_plain_len = 0U;
    uint32_t new_pos = 0U;

    if ((patch == 0) || (out == 0) || (out_len == 0) || (read_old == 0) ||
        (patch_len < 32U) || (memcmp(patch, "BSDIFF40", 8U) != 0)) {
        return -1;
    }

    ctrl_len = load_bsdiff_i64(patch + 8U);
    diff_len = load_bsdiff_i64(patch + 16U);
    new_size = load_bsdiff_i64(patch + 24U);
    if ((ctrl_len < 0) || (diff_len < 0) || (new_size <= 0) ||
        (new_size > (int64_t)out_cap) ||
        ((uint64_t)ctrl_len + (uint64_t)diff_len > (uint64_t)patch_len - 32U)) {
        return -1;
    }

    ctrl_src = patch + 32U;
    diff_src = ctrl_src + ctrl_len;
    extra_src = diff_src + diff_len;

    if (bzip2_decompress_block(ctrl_src, (uint32_t)ctrl_len,
                               s_bsdiff_ctrl_buf, sizeof(s_bsdiff_ctrl_buf),
                               &ctrl_plain_len) != 0) {
        return -1;
    }
    if (bzip2_decompress_block(diff_src, (uint32_t)diff_len,
                               s_bsdiff_diff_buf, sizeof(s_bsdiff_diff_buf),
                               &diff_plain_len) != 0) {
        return -1;
    }
    if (bzip2_decompress_block(extra_src,
                               patch_len - 32U - (uint32_t)ctrl_len - (uint32_t)diff_len,
                               s_bsdiff_extra_buf, sizeof(s_bsdiff_extra_buf),
                               &extra_plain_len) != 0) {
        return -1;
    }

    while (new_pos < (uint32_t)new_size) {
        int64_t add_len;
        int64_t extra_len;
        int64_t seek_len;
        uint32_t i;

        if (((int64_t)ctrl_plain_len - ctrl_pos) < BSDIFF_CTRL_SIZE) {
            return -1;
        }

        add_len = load_bsdiff_i64(s_bsdiff_ctrl_buf + ctrl_pos);
        extra_len = load_bsdiff_i64(s_bsdiff_ctrl_buf + ctrl_pos + 8U);
        seek_len = load_bsdiff_i64(s_bsdiff_ctrl_buf + ctrl_pos + 16U);
        ctrl_pos += BSDIFF_CTRL_SIZE;

        if ((add_len < 0) || (extra_len < 0) ||
            (add_len > (int64_t)((uint32_t)new_size - new_pos)) ||
            (extra_len > (int64_t)((uint32_t)new_size - new_pos - (uint32_t)add_len)) ||
            (add_len > ((int64_t)diff_plain_len - diff_pos)) ||
            (extra_len > ((int64_t)extra_plain_len - extra_pos))) {
            return -1;
        }

        if (copy_old_range(out + new_pos, (uint32_t)add_len, old_pos,
                           old_size, read_old, ctx) != 0) {
            return -1;
        }
        for (i = 0U; i < (uint32_t)add_len; i++) {
            out[new_pos + i] = (uint8_t)(out[new_pos + i] + s_bsdiff_diff_buf[diff_pos + i]);
        }
        new_pos += (uint32_t)add_len;
        old_pos += add_len;
        diff_pos += add_len;

        memcpy(out + new_pos, s_bsdiff_extra_buf + extra_pos, (uint32_t)extra_len);
        new_pos += (uint32_t)extra_len;
        extra_pos += extra_len;
        old_pos += seek_len;
    }

    *out_len = new_pos;
    return 0;
}
