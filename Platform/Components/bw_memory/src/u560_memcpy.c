/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_memcpy.c
Description : Optimized memory copy routines for the U560.
History:
***************************************************************************/

#include "u560_memcpy.h"

#include <stdint.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#define U560_MEMCPY_NEON_MIN_BYTES 128u

typedef uint32_t u32_alias __attribute__((__may_alias__));

static void prvMemcpyScalar(void *dst, const void *src, size_t len)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    if ((((uintptr_t)d ^ (uintptr_t)s) & 0x3u) == 0u)
    {
        while ((((uintptr_t)d) & 0x3u) != 0u)
        {
            if (len == 0u)
            {
                return;
            }

            *d++ = *s++;
            len--;
        }

        if (len >= sizeof(u32_alias))
        {
            u32_alias *dw = (u32_alias *)d;
            const u32_alias *sw = (const u32_alias *)s;

            while (len >= 32u)
            {
                dw[0] = sw[0];
                dw[1] = sw[1];
                dw[2] = sw[2];
                dw[3] = sw[3];
                dw[4] = sw[4];
                dw[5] = sw[5];
                dw[6] = sw[6];
                dw[7] = sw[7];
                dw += 8;
                sw += 8;
                len -= 32u;
            }

            while (len >= sizeof(u32_alias))
            {
                *dw++ = *sw++;
                len -= sizeof(u32_alias);
            }

            d = (uint8_t *)dw;
            s = (const uint8_t *)sw;
        }
    }

    while (len != 0u)
    {
        *d++ = *s++;
        len--;
    }
}

static size_t prvMemcpyHeadBytes(const void *dst, size_t len)
{
    uintptr_t dst_align = (uintptr_t)dst & 0xFu;
    size_t head;

    if (dst_align == 0u)
    {
        return 0u;
    }

    head = 16u - (size_t)dst_align;
    if (head > len)
    {
        head = len;
    }

    return head;
}

static void prvMemcpyBurst16Aligned(uint8_t *dst, const uint8_t *src, size_t len)
{
#if defined(__arm__) || defined(__thumb__)
    size_t blocks = len / 16u;

    if (blocks != 0u)
    {
        __asm volatile(
            "1:                         \n\t"
            "pld [%1, #0x40]            \n\t"
            "ldmia %1!, {r3,r4,r5,r6}   \n\t"
            "stmia %0!, {r3,r4,r5,r6}   \n\t"
            "subs %2, %2, #1            \n\t"
            "bne 1b                     \n\t"
            : "+r"(dst), "+r"(src), "+r"(blocks)
            :
            : "r3", "r4", "r5", "r6", "cc", "memory");
    }
#else
    prvMemcpyScalar(dst, src, len);
#endif
}

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
static void prvMemcpyNeonAligned(uint8_t *dst, const uint8_t *src, size_t len)
{
    while (len >= 64u)
    {
        uint8x16_t q0;
        uint8x16_t q1;
        uint8x16_t q2;
        uint8x16_t q3;

        __builtin_prefetch(src + 192u, 0, 3);

        q0 = vld1q_u8(src);
        q1 = vld1q_u8(src + 16u);
        q2 = vld1q_u8(src + 32u);
        q3 = vld1q_u8(src + 48u);
        vst1q_u8(dst, q0);
        vst1q_u8(dst + 16u, q1);
        vst1q_u8(dst + 32u, q2);
        vst1q_u8(dst + 48u, q3);

        src += 64u;
        dst += 64u;
        len -= 64u;
    }

    if (len >= 16u)
    {
        prvMemcpyBurst16Aligned(dst, src, len & ~(size_t)0xFu);
    }
}
#endif

void *memcpy_burst16(void *dst, const void *src, size_t len)
{
    void *out = dst;
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t body;
    size_t tail;

    if ((dst == src) || (len == 0u))
    {
        return out;
    }

    if ((((uintptr_t)d | (uintptr_t)s) & 0x3u) != 0u)
    {
        prvMemcpyScalar(d, s, len);
        return out;
    }

    body = len & ~(size_t)0xFu;
    tail = len - body;

    if (body != 0u)
    {
        prvMemcpyBurst16Aligned(d, s, body);
        d += body;
        s += body;
    }

    if (tail != 0u)
    {
        prvMemcpyScalar(d, s, tail);
    }

    return out;
}

void *memcpy_neon(void *dst, const void *src, size_t len)
{
    void *out = dst;

    if ((dst == src) || (len == 0u))
    {
        return out;
    }

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if ((len >= U560_MEMCPY_NEON_MIN_BYTES) &&
        ((((uintptr_t)dst | (uintptr_t)src) & 0x3u) == 0u))
    {
        size_t head = prvMemcpyHeadBytes(dst, len);
        uint8_t *d = (uint8_t *)dst;
        const uint8_t *s = (const uint8_t *)src;

        if (head != 0u)
        {
            prvMemcpyScalar(d, s, head);
            d += head;
            s += head;
            len -= head;
        }

        if (len >= 16u)
        {
            size_t body = len & ~(size_t)0xFu;
            size_t tail = len - body;

            prvMemcpyNeonAligned(d, s, body);
            if (tail != 0u)
            {
                prvMemcpyScalar(d + body, s + body, tail);
            }
            return out;
        }
    }
#endif

    return memcpy_burst16(dst, src, len);
}
