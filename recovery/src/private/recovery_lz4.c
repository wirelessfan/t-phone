/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_lz4.c
Description : LZ4 block compression and decompression for Recovery.
History:
***************************************************************************/

#include "recovery_lz4.h"

#include <string.h>

#define LZ4_HASH_BITS 14U
#define LZ4_HASH_SIZE (1U << LZ4_HASH_BITS)
#define LZ4_INVALID_POS 0xFFFFFFFFU

static uint32_t s_hash_table[LZ4_HASH_SIZE] __attribute__((aligned(64), section(".recovery_work")));

static uint32_t read_len(const uint8_t **ip, const uint8_t *iend, uint32_t base)
{
    uint32_t len = base;

    if (base == 15U) {
        while (*ip < iend) {
            uint8_t v = **ip;
            (*ip)++;
            len += v;
            if (v != 255U) {
                break;
            }
        }
    }
    return len;
}

static uint32_t read32(const uint8_t *p)
{
    uint32_t v;

    memcpy(&v, p, sizeof(v));
    return v;
}

static uint32_t lz4_hash(uint32_t v)
{
    return (v * 2654435761UL) >> (32U - LZ4_HASH_BITS);
}

static int write_len(uint8_t **op, uint8_t *oend, uint32_t len)
{
    while (len >= 255U) {
        if (*op >= oend) {
            return -1;
        }
        *(*op)++ = 255U;
        len -= 255U;
    }
    if (*op >= oend) {
        return -1;
    }
    *(*op)++ = (uint8_t)len;
    return 0;
}

int recovery_lz4_decompress_safe(const uint8_t *src, uint32_t src_len,
                                 uint8_t *dst, uint32_t dst_cap)
{
    const uint8_t *ip = src;
    const uint8_t *iend = src + src_len;
    uint8_t *op = dst;
    uint8_t *oend = dst + dst_cap;

    while (ip < iend) {
        uint8_t token = *ip++;
        uint32_t lit_len = read_len(&ip, iend, (uint32_t)(token >> 4));
        const uint8_t *match;
        uint32_t match_len;
        uint32_t offset;

        if (((uint32_t)(iend - ip) < lit_len) || ((uint32_t)(oend - op) < lit_len)) {
            return -1;
        }
        memcpy(op, ip, lit_len);
        ip += lit_len;
        op += lit_len;

        if (ip == iend) {
            return (int)(op - dst);
        }
        if ((uint32_t)(iend - ip) < 2U) {
            return -1;
        }

        offset = (uint32_t)ip[0] | ((uint32_t)ip[1] << 8);
        ip += 2;
        if ((offset == 0U) || (offset > (uint32_t)(op - dst))) {
            return -1;
        }

        match_len = read_len(&ip, iend, (uint32_t)(token & 0x0FU)) + 4U;
        if ((uint32_t)(oend - op) < match_len) {
            return -1;
        }

        match = op - offset;
        while (match_len-- != 0U) {
            *op++ = *match++;
        }
    }

    return (int)(op - dst);
}

int recovery_lz4_compress_default(const uint8_t *src, uint32_t src_len,
                                  uint8_t *dst, uint32_t dst_cap)
{
    const uint8_t *anchor = src;
    const uint8_t *ip = src;
    const uint8_t *iend = src + src_len;
    const uint8_t *matchlimit = (src_len >= 4U) ? (iend - 4U) : src;
    uint8_t *op = dst;
    uint8_t *oend = dst + dst_cap;
    uint32_t i;

    if ((src == 0) || (dst == 0) || (dst_cap == 0U)) {
        return -1;
    }

    for (i = 0U; i < LZ4_HASH_SIZE; i++) {
        s_hash_table[i] = LZ4_INVALID_POS;
    }

    while (ip <= matchlimit) {
        uint32_t pos = (uint32_t)(ip - src);
        uint32_t h = lz4_hash(read32(ip));
        uint32_t ref_pos = s_hash_table[h];
        const uint8_t *ref;

        s_hash_table[h] = pos;
        if ((ref_pos == LZ4_INVALID_POS) || ((pos - ref_pos) > 65535U)) {
            ip++;
            continue;
        }

        ref = src + ref_pos;
        if (read32(ref) == read32(ip)) {
            uint8_t *token;
            uint32_t lit_len = (uint32_t)(ip - anchor);
            uint32_t match_len = 4U;
            uint32_t offset = pos - ref_pos;
            uint32_t ml_code;

            if (op >= oend) {
                return -1;
            }
            token = op++;
            if (lit_len >= 15U) {
                *token = 0xF0U;
                if (write_len(&op, oend, lit_len - 15U) != 0) {
                    return -1;
                }
            } else {
                *token = (uint8_t)(lit_len << 4);
            }

            if (((uint32_t)(oend - op) < (lit_len + 2U))) {
                return -1;
            }
            memcpy(op, anchor, lit_len);
            op += lit_len;
            *op++ = (uint8_t)offset;
            *op++ = (uint8_t)(offset >> 8);

            while (((ip + match_len) < iend) &&
                   ((ref + match_len) < iend) &&
                   (ip[match_len] == ref[match_len])) {
                match_len++;
            }

            ml_code = match_len - 4U;
            if (ml_code >= 15U) {
                *token |= 0x0FU;
                if (write_len(&op, oend, ml_code - 15U) != 0) {
                    return -1;
                }
            } else {
                *token |= (uint8_t)ml_code;
            }

            ip += match_len;
            anchor = ip;
        } else {
            ip++;
        }
    }

    if (anchor < iend) {
        uint32_t lit_len = (uint32_t)(iend - anchor);
        uint8_t *token;

        if (op >= oend) {
            return -1;
        }
        token = op++;
        if (lit_len >= 15U) {
            *token = 0xF0U;
            if (write_len(&op, oend, lit_len - 15U) != 0) {
                return -1;
            }
        } else {
            *token = (uint8_t)(lit_len << 4);
        }
        if ((uint32_t)(oend - op) < lit_len) {
            return -1;
        }
        memcpy(op, anchor, lit_len);
        op += lit_len;
    }

    return (int)(op - dst);
}
