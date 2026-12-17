/*==============================================================================
File Name: spim_general.h
Description: OS-independent FreeRTOS/Newlib shim for SPIM IME engine (U560 T-Phone).
==============================================================================*/
#ifndef _SPIM_GENERAL_H_
#define _SPIM_GENERAL_H_

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "FreeRTOS.h"

#ifndef SPIM_ASSERT
#define SPIM_ASSERT(_EXP) ((void)(_EXP))
#endif

#define SPIM_MALLOC(_SIZE)            pvPortMalloc((size_t)(_SIZE))
#define SPIM_FREE(_PTR)               vPortFree((_PTR))
#define SPIM_MEMCPY(_DST, _SRC, _CNT) memcpy((_DST), (_SRC), (size_t)(_CNT))
#define SPIM_MEMSET(_ADDR, _VAL, _CNT) memset((_ADDR), (_VAL), (size_t)(_CNT))

#define SPIM_ARR_SIZE(_a) (sizeof(_a) / sizeof((_a)[0]))
#define SPIM_ISLOWER(_c)  ('a' <= (_c) && (_c) <= 'z')

typedef int8_t   SPIM_INT8;
typedef int16_t  SPIM_INT16;
typedef int32_t  SPIM_INT32;
typedef uint8_t  SPIM_UINT8;
typedef uint16_t SPIM_UINT16;
typedef uint32_t SPIM_UINT32;
typedef uint8_t  SPIM_BOOLEAN;

#ifndef BOOLEAN
typedef uint8_t  BOOLEAN;
#endif

#ifndef TRUE
#define TRUE  1
#endif

#ifndef FALSE
#define FALSE 0
#endif

#ifndef PNULL
#define PNULL NULL
#endif

#endif /* _SPIM_GENERAL_H_ */
