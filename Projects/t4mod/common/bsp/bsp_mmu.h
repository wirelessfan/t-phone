/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bsp_mmu.h
Description : Cortex-A7 memory mappings and MMU setup.
History:
***************************************************************************/

#ifndef BSP_MMU_H
#define BSP_MMU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bsp_mmu_init(void);
void bsp_mmu_enable(void);
void bsp_mmu_disable(void);
void bsp_mmu_invalidate_tlb(void);
void bsp_mmu_invalidate_branch_predictor(void);
/* Permanent CP lease, up to 2 MiB; rounds to at most 3 covering 1 MiB
 * sections, identity/XN. The entire grant must remain in CP DRAM. */
int bsp_mmu_map_cp_lease_cached(uint32_t start, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* BSP_MMU_H */
