/**
 * @file
 * Compiler/platform abstraction for lwIP
 * 
 * This file provides compiler and platform-specific definitions for lwIP.
 */

#ifndef LWIP_ARCH_CC_H
#define LWIP_ARCH_CC_H

/* Basic type definitions */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Define timeval structure for lwIP sockets */
#ifndef _TIMEVAL_DEFINED
#define _TIMEVAL_DEFINED
struct timeval {
    long tv_sec;         /* seconds */
    long tv_usec;        /* and microseconds */
};
#endif

/* Byte order definitions */
#ifndef BYTE_ORDER
#define BYTE_ORDER LITTLE_ENDIAN
#endif

/* Data type definitions */
typedef uint8_t     u8_t;
typedef int8_t      s8_t;
typedef uint16_t    u16_t;
typedef int16_t     s16_t;
typedef uint32_t    u32_t;
typedef int32_t     s32_t;

/* Memory alignment */
typedef uintptr_t   mem_ptr_t;

/* Compiler hints for packing structures */
#define PACK_STRUCT_FIELD(x)    x
#define PACK_STRUCT_STRUCT      __attribute__((packed))
#define PACK_STRUCT_BEGIN
#define PACK_STRUCT_END

/* Platform-specific diagnostic output */
extern int io_printf(const char *fmt, ...);
#define LWIP_PLATFORM_DIAG(x)   do { io_printf x; } while(0)
#define LWIP_PLATFORM_ASSERT(x) do { \
    io_printf("lwIP assertion \"%s\" failed at line %d in %s\n", x, __LINE__, __FILE__); \
    while(1); \
} while(0)

/* Random number generator - use simple implementation for now */
#define LWIP_RAND()             ((u32_t)rand())

#endif /* LWIP_ARCH_CC_H */
