/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cp_assert_reason.c
Description : Decoding of CP assertion reasons.
History:
***************************************************************************/

#include "u560_cp_assert_reason.h"

size_t u560_cp_assert_reason_text(char *dst, size_t capacity,
                                 const void *data, uint32_t size, int framed)
{
    const uint8_t *src = data;
    size_t used = 0;
    if (capacity == 0u) return 0;
    dst[0] = '\0';
    if (src == NULL) return 0;
    if (framed) {
        uint32_t total;
        if (size < 44u || src[0] != 0x7eu || src[1] != 0x7eu ||
            src[2] != 0x7eu || src[3] != 0x7eu) return 0;
        total = ((uint32_t)src[4] | ((uint32_t)src[5] << 8)) + 8u;
        if (total < 44u || total > size) return 0;
        src += 44u;
        size = total - 44u;
    }
    while (used < size && used + 1u < capacity && src[used] != '\0') {
        uint8_t ch = src[used];
        dst[used] = ((ch >= 32u && ch < 127u) || ch == '\r' || ch == '\n' || ch == '\t') ? (char)ch : '.';
        ++used;
    }
    dst[used] = '\0';
    return used;
}
