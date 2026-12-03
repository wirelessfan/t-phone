/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_memcpy.h
Description : Optimized memory copy routines for the U560.
History:
***************************************************************************/

#ifndef U560_MEMCPY_H
#define U560_MEMCPY_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * memcpy semantics: source and destination must not overlap.
 * Uses integer-register burst copy when alignment allows.
 */
void *memcpy_burst16(void *dst, const void *src, size_t len);

/*
 * memcpy semantics: source and destination must not overlap.
 * Uses an explicit NEON path when available and worthwhile, otherwise falls back.
 */
void *memcpy_neon(void *dst, const void *src, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* U560_MEMCPY_H */
