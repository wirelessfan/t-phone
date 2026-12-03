/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bsp_mmu.c
Description : Cortex-A7 memory mappings and MMU setup.
History:
***************************************************************************/

#include <stdint.h>

#include "core_ca.h"

#include "bsp_mmu.h"
#include "bsp_cache.h"
#include "u560_addr.h"

/*
 * U560 AP memory map (identity VA=PA):
 * - U560_CP_DRAM_BASE..(U560_CP_DRAM_BASE + 23 MiB) : CP DRAM window, normal non-cacheable
 * - AP cached/NC section spans come from u560_addr.h:
 *   T4: 7 + 2 MiB; recovery: 28 + 4 MiB (including CP work memory);
 *   P1: 6 + 3 MiB. T4 MAIN shares the cached application sections.
 * - 0x00200000..0x003FFFFF : low-mem CM3 dump windows, normal non-cacheable (2 MiB)
 * - 0x80800000..0x808FFFFF : LLRAM window normal, non-cacheable (1 MiB)
 * - 0x80900000..0x810FFFFF : LLRAM extension for CP dump, normal non-cacheable (8 MiB)
 * - 0x88000000..0x880FFFFF : CP mem dump window, normal non-cacheable (1 MiB)
 * - 0x90000000..0x908FFFFF : CP mem dump window, normal non-cacheable (9 MiB)
 * - 0x60200000..0x602FFFFF : AP/CP shared SRAM, normal, non-cacheable (1 MiB section)
 * - 0x60000000..0x6FFFFFFF : SoC peripherals, device, XN (256 MiB), except shared SRAM window
 */
#define U560_PERIPH_PRE_RTT_MB    2u
#define U560_PERIPH_POST_RTT_BASE 0x60300000u
#define U560_PERIPH_POST_RTT_MB   253u

/* 16KiB level-1 short-descriptor translation table (4096 entries). */
static uint32_t s_l1_table[4096] __attribute__((aligned(16384), section(".bss.mmu_table")));
/* Normal BSS survives deep sleep. SystemInit rebuilds the table on resume,
 * so retain the accepted lease independently of the table itself. */
#if U560_CP_MAINBUF_EXT_SUPPORTED
static uint32_t s_cp_lease_start;
static uint32_t s_cp_lease_sections;

static void prvRestoreInterruptMasks(uint32_t saved_cpsr)
{
    /* Restore only I/F, preserving the current ARM/Thumb state and flags. */
    if ((saved_cpsr & 0x40u) == 0u) __asm volatile("cpsie f" ::: "memory");
    if ((saved_cpsr & 0x80u) == 0u) __enable_irq();
}
#endif

static void prvWriteTtbcr(uint32_t value)
{
    __asm volatile("mcr p15, 0, %0, c2, c0, 2" : : "r"(value));
    __ISB();
}

void bsp_mmu_invalidate_tlb(void)
{
    MMU_InvalidateTLB();
    __DSB();
    __ISB();
}

void bsp_mmu_invalidate_branch_predictor(void)
{
    __set_BPIALL(0u);
    __DSB();
    __ISB();
}

void bsp_mmu_init(void)
{
    mmu_region_attributes_Type region;
    uint32_t sect_normal_cached;
    uint32_t sect_normal_nocache;
    uint32_t sect_device;

    /* Default to faulting entries for the whole 4GiB VA space. */
    MMU_TTSection(s_l1_table, 0u, 0u, 4096u, DESCRIPTOR_FAULT);

    section_normal(sect_normal_cached, region);
    section_normal_nc(sect_normal_nocache, region);
    /*
     * CMSIS helper macros currently set S=1 for normal memory descriptors.
     * Keep DRAM regions non-shareable in this single-core profile so cached
     * DRAM behavior is not constrained by shareable-memory rules.
     */
    MMU_SharedSection(&sect_normal_cached, NON_SHARED);
    MMU_SharedSection(&sect_normal_nocache, NON_SHARED);

    region.rg_t = SECTION;
    region.domain = 0x0;
    region.e_t = ECC_DISABLED;
    region.g_t = GLOBAL;
    region.inner_norm_t = NON_CACHEABLE;
    region.outer_norm_t = NON_CACHEABLE;
    region.mem_t = SHARED_DEVICE;
    region.sec_t = SECURE;
    region.xn_t = NON_EXECUTE;
    region.priv_t = RW;
    region.user_t = RW;
    region.sh_t = SHARED;
    MMU_GetSectionDescriptor(&sect_device, region);

    /* DMA/LLRAM windows should not execute. */
    MMU_XNSection(&sect_normal_nocache, NON_EXECUTE);

#ifndef U560_RECOVERY_FULL_HYPERRAM
    MMU_TTSection(s_l1_table,
                  U560_CP_DRAM_BASE,
                  U560_CP_DRAM_BASE,
                  U560_CP_DRAM_MB,
                  sect_normal_nocache);
#if U560_CP_MAINBUF_EXT_SUPPORTED
    if (s_cp_lease_sections != 0u)
    {
        uint32_t lease_cached = sect_normal_cached;
        MMU_XNSection(&lease_cached, NON_EXECUTE);
        MMU_TTSection(s_l1_table, s_cp_lease_start, s_cp_lease_start, s_cp_lease_sections, lease_cached);
    }
#endif
#endif
    MMU_TTSection(s_l1_table,
                  U560_DRAM_MMU_CACHED_BASE,
                  U560_DRAM_MMU_CACHED_BASE,
                  U560_DRAM_MMU_CACHED_MB,
                  sect_normal_cached);
    MMU_TTSection(s_l1_table, U560_DRAM_DMA_BASE, U560_DRAM_DMA_BASE, U560_DRAM_DMA_MB, sect_normal_nocache);
    MMU_TTSection(s_l1_table, U560_LLRAM_BASE, U560_LLRAM_BASE, U560_LLRAM_MB, sect_normal_nocache);

    /* CM3/CP crash-dump windows (populated from phyDumpCtrl.memDesc). */
    MMU_TTSection(s_l1_table, 0x00200000u, 0x00200000u, 1u, sect_normal_nocache);
    MMU_TTSection(s_l1_table, 0x00300000u, 0x00300000u, 1u, sect_normal_nocache);
    MMU_TTSection(s_l1_table, 0x80900000u, 0x80900000u, 8u, sect_normal_nocache);
    MMU_TTSection(s_l1_table, 0x88000000u, 0x88000000u, 1u, sect_normal_nocache);
    MMU_TTSection(s_l1_table, 0x90000000u, 0x90000000u, 9u, sect_normal_nocache);

    MMU_TTSection(s_l1_table, U560_PERIPH_BASE, U560_PERIPH_BASE, U560_PERIPH_PRE_RTT_MB, sect_device);
    MMU_TTSection(s_l1_table, U560_TOPRAM_SHARED_BASE, U560_TOPRAM_SHARED_BASE,
                  U560_TOPRAM_SHARED_SIZE / U560_MIB, sect_normal_nocache);
    MMU_TTSection(s_l1_table,
                  U560_PERIPH_POST_RTT_BASE,
                  U560_PERIPH_POST_RTT_BASE,
                  U560_PERIPH_POST_RTT_MB,
                  sect_device);

    /*
     * TTBR0 attributes:
     * - IRGN/RGN = WB/WA for table walks.
     * - Non-shared walk attributes.
     */
    prvWriteTtbcr(0u);
    __set_TTBR0((((uint32_t)s_l1_table) & 0xFFFFC000u) | 0x48u);
    __ISB();

    /* Domain 0 is client; all entries are built for domain 0. */
    __set_DACR(1u);
    __ISB();
}

void bsp_mmu_enable(void)
{
    bsp_mmu_invalidate_tlb();
    MMU_Enable();
    __DSB();
    __ISB();
}

void bsp_mmu_disable(void)
{
    MMU_Disable();
    __DSB();
    __ISB();
}

int bsp_mmu_map_cp_lease_cached(uint32_t start, uint32_t len)
{
#if U560_CP_MAINBUF_EXT_SUPPORTED
    mmu_region_attributes_Type region;
    uint32_t cached, nc, irq_state;
    uint32_t map_start, sections, i;
    volatile uint32_t *entry;

    if (len == 0u || len > U560_CP_MAINBUF_EXT_MAX_SIZE ||
        start < U560_CP_DRAM_BASE || start > U560_CP_DRAM_BASE + U560_CP_DRAM_SIZE - len)
        return -1;
    section_normal(cached, region);
    section_normal_nc(nc, region);
    MMU_SharedSection(&cached, NON_SHARED);
    MMU_SharedSection(&nc, NON_SHARED);
    MMU_XNSection(&cached, NON_EXECUTE);
    MMU_XNSection(&nc, NON_EXECUTE);
    map_start = start & ~(U560_MIB - 1u);
    sections = ((start + len - 1u) >> 20) - (map_start >> 20) + 1u;
    entry = &s_l1_table[map_start >> 20];
    irq_state = __get_CPSR();
    __asm volatile("cpsid if" ::: "memory");
    if (s_cp_lease_sections != 0u)
    {
        prvRestoreInterruptMasks(irq_state);
        return -1;
    }
    /* Up to 2 MiB can cover 3 sections when start is not section-aligned.
     * Validate the entire span before changing any section. */
    for (i = 0u; i < sections; i++)
    {
        if (entry[i] != ((map_start + i * U560_MIB) | nc))
        {
            prvRestoreInterruptMasks(irq_state);
            return -1;
        }
    }
    /* Round only the MMU span. MAIN uses exactly the CP grant; AP does not
     * touch the remaining CP memory except during assert dump. */
    bsp_dcache_invalidate_range(map_start, sections * U560_MIB);
    __DSB();
    /* Break before make for all affected sections. TTBR0 walks are cached. */
    for (i = 0u; i < sections; i++) entry[i] = DESCRIPTOR_FAULT;
    bsp_dcache_clean_range((uintptr_t)entry, sections * sizeof(*entry));
    __DSB();
    bsp_mmu_invalidate_tlb();
    for (i = 0u; i < sections; i++) entry[i] = (map_start + i * U560_MIB) | cached;
    bsp_dcache_clean_range((uintptr_t)entry, sections * sizeof(*entry));
    __DSB();
    bsp_mmu_invalidate_tlb();
    s_cp_lease_start = map_start;
    s_cp_lease_sections = sections;
    prvRestoreInterruptMasks(irq_state);
    return 0;
#else
    (void)start;
    (void)len;
    return -1;
#endif
}
