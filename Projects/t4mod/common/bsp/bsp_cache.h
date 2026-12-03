/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bsp_cache.h
Description : Cortex-A7 cache maintenance.
History:
***************************************************************************/

#ifndef BSP_CACHE_H
#define BSP_CACHE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bsp_icache_enable(void);
void bsp_icache_disable(void);
void bsp_dcache_enable(void);
void bsp_dcache_disable(void);
void bsp_branch_predictor_enable(void);
void bsp_branch_predictor_disable(void);

void bsp_cache_enable(void);
void bsp_cache_disable(void);

void bsp_branch_predictor_invalidate_all(void);
void bsp_icache_invalidate_all(void);
void bsp_dcache_clean_all(void);
void bsp_dcache_invalidate_all(void);
void bsp_dcache_clean_invalidate_all(void);

void bsp_dcache_clean_range(uintptr_t addr, size_t len);
void bsp_dcache_invalidate_range(uintptr_t addr, size_t len);
void bsp_dcache_clean_invalidate_range(uintptr_t addr, size_t len);

uint32_t bsp_icache_line_size(void);
uint32_t bsp_dcache_line_size(void);
uint32_t bsp_cache_line_size(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_CACHE_H */
