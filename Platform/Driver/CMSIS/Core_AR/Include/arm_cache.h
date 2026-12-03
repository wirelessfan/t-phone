/******************************************************************************
* Copyright (c) 2010 - 2020 Xilinx, Inc.  All rights reserved.
* SPDX-License-Identifier: MIT
******************************************************************************/

/*****************************************************************************/
/**
*
* @file arm_cache.h
*
* @addtogroup a9_cache_apis Cortex A9 Processor Cache Functions
*
* Cache functions provide access to cache related operations such as flush
* and invalidate for instruction and data caches. It gives option to perform
* the cache operations on a single cacheline, a range of memory and an entire
* cache.
*
* @{
*
* <pre>
* MODIFICATION HISTORY:
*
* Ver   Who  Date     Changes
* ----- ---- -------- -----------------------------------------------
* 1.00a ecm  01/29/10 First release
* 3.04a sdm  01/02/12 Remove redundant dsb/dmb instructions in cache maintenance
*		      APIs.
* 6.8   aru  09/06/18 Removed compilation warnings for ARMCC toolchain.
* </pre>
*
******************************************************************************/
#ifndef ARM_CACHE_H
#define ARM_CACHE_H

#include "stdint.h"
#include "stddef.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __GNUC__

#define asm_cp15_inval_dc_line_mva_poc(param) __asm__ __volatile__("mcr " \
			ARMREG_CP15_INVAL_DC_LINE_MVA_POC :: "r" (param));

#define asm_cp15_clean_inval_dc_line_mva_poc(param) __asm__ __volatile__("mcr " \
			ARMREG_CP15_CLEAN_INVAL_DC_LINE_MVA_POC :: "r" (param));

#define asm_cp15_inval_ic_line_mva_pou(param) __asm__ __volatile__("mcr " \
			ARMREG_CP15_INVAL_IC_LINE_MVA_POU :: "r" (param));

#define asm_cp15_inval_dc_line_sw(param) __asm__ __volatile__("mcr " \
			ARMREG_CP15_INVAL_DC_LINE_SW :: "r" (param));

#define asm_cp15_clean_inval_dc_line_sw(param) __asm__ __volatile__("mcr " \
			ARMREG_CP15_CLEAN_INVAL_DC_LINE_SW :: "r" (param));


#endif

void Cache_L1DCacheEnable(void);
void Cache_L1DCacheDisable(void);
void Cache_L1DCacheInvalidate(void);
void Cache_L1DCacheInvalidateLine(uint32_t adr);
void Cache_L1DCacheFlush(void);
void Cache_L1DCacheFlushLine(uint32_t adr);
void Cache_L1DCacheStoreLine(uint32_t adr);
void Cache_L1ICacheEnable(void);
void Cache_L1ICacheDisable(void);
void Cache_L1ICacheInvalidate(void);
void Cache_L1ICacheInvalidateLine(uint32_t adr);

void Cache_DCacheEnable(void);
void Cache_DCacheDisable(void);
void Cache_DCacheInvalidate(void);
void Cache_DCacheInvalidateRange(intptr_t adr, uint32_t len);
void Cache_DCacheFlush(void);
void Cache_DCacheFlushRange(intptr_t adr, uint32_t len);

void Cache_ICacheEnable(void);
void Cache_ICacheDisable(void);
void Cache_ICacheInvalidate(void);
void Cache_ICacheInvalidateRange(intptr_t adr, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif
/**
* @} End of "addtogroup a9_cache_apis".
*/
