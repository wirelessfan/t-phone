/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_assert_pages.c
Description : Ordering of pages in CP assertion reports.
History:
***************************************************************************/

#include "u560_cp_assert_pages.h"
#include <string.h>

#define PAGE_BYTES 8192u

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void u560_cp_assert_order_pages(uint8_t *dst, const uint8_t *src, unsigned time_offset)
{
    uint32_t first[4] = {0};
    uint32_t order[4];
    unsigned page, i;
    for (page = 0; page < 4; ++page) {
        const uint8_t *bytes = src + page * PAGE_BYTES;
        unsigned pos;
        order[page] = page;
        /* Page control startTime may already have been cleared when sent.
         * Recover the first complete frame's timestamp from the raw bytes. */
        for (pos = 0; pos + 16u <= PAGE_BYTES; ++pos) {
            uint32_t len;
            if (read_u32(bytes + pos) != 0x7e7e7e7eu) continue;
            len = (read_u32(bytes + pos + 4u) & 0xffffu) + 8u;
            if (len < 16u || len > PAGE_BYTES - pos) continue;
            first[page] = read_u32(bytes + pos + time_offset);
            if (first[page] != 0u) break;
        }
    }
    /* Stable insertion sort over four pages. Signed subtraction handles a
     * single 32-bit time wrap for the short interval retained by this ring. */
    for (i = 1; i < 4; ++i) {
        uint32_t key = order[i];
        unsigned j = i;
        while (j && first[key] &&
               (!first[order[j - 1u]] || (int32_t)(first[key] - first[order[j - 1u]]) < 0)) {
            order[j] = order[j - 1u];
            --j;
        }
        order[j] = key;
    }
    for (i = 0; i < 4; ++i) {
        memcpy(dst + i * PAGE_BYTES, src + order[i] * PAGE_BYTES, PAGE_BYTES);
    }
}
