/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : basic_types.h
Description : Basic platform data types.
History:
***************************************************************************/

#ifndef BASIC_TYPES_H
#define BASIC_TYPES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;
typedef int64_t  s64;
typedef uintptr_t UINTPTR;

#ifndef INLINE
#define INLINE __inline__
#endif

#ifdef __cplusplus
}
#endif

#endif /* BASIC_TYPES_H */
