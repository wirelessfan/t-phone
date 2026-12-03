/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bsp_cache.c
Description : Cortex-A7 cache maintenance.
History:
***************************************************************************/

#include "core_ca.h"

#include "bsp_cache.h"

/*
 * U560-P1 uses the Cortex-A7 integrated cache hierarchy, so cache control is
 * done through architected CP15/SCTLR maintenance operations instead of an
 * external PL310/L2C register block.
 */

#define BSP_CACHE_LINE_MIN 32u

enum {
    BSP_DCACHE_OP_INVALIDATE = 0,
    BSP_DCACHE_OP_CLEAN = 1,
    BSP_DCACHE_OP_CLEAN_INVALIDATE = 2,
};

static uint32_t prv_read_ctr(void)
{
    uint32_t ctr;

    __asm volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    return ctr;
}

static uintptr_t prv_align_down(uintptr_t addr, uint32_t align)
{
    return addr & ~((uintptr_t)align - 1u);
}

static uint32_t prv_log2_up(uint32_t value)
{
    uint32_t log2 = 0u;
    uint32_t probe = 1u;

    while (probe < value)
    {
        probe <<= 1u;
        log2++;
    }

    return log2;
}

static uint32_t prv_cache_line_size_from_ctr(uint32_t shift)
{
    uint32_t ctr = prv_read_ctr();
    uint32_t line_shift = (ctr >> shift) & 0xFu;
    uint32_t line_size = 4u << line_shift;

    if (line_size < BSP_CACHE_LINE_MIN)
    {
        line_size = BSP_CACHE_LINE_MIN;
    }

    return line_size;
}

static int prv_icache_enabled(void)
{
    return (__get_SCTLR() & SCTLR_I_Msk) != 0u;
}

static int prv_dcache_enabled(void)
{
    return (__get_SCTLR() & SCTLR_C_Msk) != 0u;
}

static void prv_dcache_op_all_levels(uint32_t op)
{
    uint32_t clidr = __get_CLIDR();
    uint32_t csselr_saved = __get_CSSELR();
    uint32_t level;

    for (level = 0u; level < 7u; level++)
    {
        uint32_t cache_type = (clidr >> (level * 3u)) & 0x7u;

        if ((cache_type >= 2u) && (cache_type <= 4u))
        {
            uint32_t ccsidr;
            uint32_t set_count;
            uint32_t way_count;
            uint32_t line_shift;
            uint32_t way_shift;
            int32_t way;

            __set_CSSELR(level << 1u);
            __ISB();

            ccsidr = __get_CCSIDR();
            set_count = ((ccsidr >> 13u) & 0x7fffu) + 1u;
            way_count = ((ccsidr >> 3u) & 0x03ffu) + 1u;
            line_shift = (ccsidr & 0x7u) + 4u;
            way_shift = 32u - prv_log2_up(way_count);

            for (way = (int32_t)way_count - 1; way >= 0; way--)
            {
                int32_t set;

                for (set = (int32_t)set_count - 1; set >= 0; set--)
                {
                    uint32_t setway = (level << 1u) |
                                      (((uint32_t)set) << line_shift) |
                                      (((uint32_t)way) << way_shift);

                    switch (op)
                    {
                        case BSP_DCACHE_OP_INVALIDATE:
                            __set_DCISW(setway);
                            break;
                        case BSP_DCACHE_OP_CLEAN:
                            __set_DCCSW(setway);
                            break;
                        default:
                            __set_DCCISW(setway);
                            break;
                    }
                }
            }
        }
    }

    __DSB();
    __set_CSSELR(csselr_saved);
    __ISB();
}

static void prv_dcache_op_range(uintptr_t start, uintptr_t end, uint32_t op)
{
    uint32_t line_size;

    if (start >= end)
    {
        return;
    }

    line_size = bsp_dcache_line_size();
    __DMB();

    if ((start & (line_size - 1u)) != 0u)
    {
        start &= ~((uintptr_t)line_size - 1u);
        if (op == BSP_DCACHE_OP_INVALIDATE)
        {
            __set_DCCIMVAC((uint32_t)start);
            start += line_size;
        }
    }

    while (start < end)
    {
        switch (op)
        {
            case BSP_DCACHE_OP_INVALIDATE:
                if ((start + line_size) <= end)
                {
                    __set_DCIMVAC((uint32_t)start);
                }
                else
                {
                    __set_DCCIMVAC((uint32_t)start);
                }
                break;
            case BSP_DCACHE_OP_CLEAN:
                __set_DCCMVAC((uint32_t)start);
                break;
            default:
                __set_DCCIMVAC((uint32_t)start);
                break;
        }

        start += line_size;
    }

    __DSB();
}

uint32_t bsp_icache_line_size(void)
{
    return prv_cache_line_size_from_ctr(0u);
}

uint32_t bsp_dcache_line_size(void)
{
    return prv_cache_line_size_from_ctr(16u);
}

uint32_t bsp_cache_line_size(void)
{
    return bsp_dcache_line_size();
}

void bsp_icache_enable(void)
{
    uint32_t sctlr;

    if (prv_icache_enabled())
    {
        return;
    }

    __set_ICIALLU(0u);
    __DSB();

    sctlr = __get_SCTLR() | SCTLR_I_Msk;
    __set_SCTLR(sctlr);
    __ISB();
}

void bsp_icache_disable(void)
{
    uint32_t sctlr;

    if (!prv_icache_enabled())
    {
        return;
    }

    __set_ICIALLU(0u);
    __DSB();

    sctlr = __get_SCTLR() & ~SCTLR_I_Msk;
    __set_SCTLR(sctlr);
    __ISB();
}

void bsp_dcache_enable(void)
{
    uint32_t sctlr;

    if (prv_dcache_enabled())
    {
        return;
    }

    bsp_dcache_invalidate_all();

    sctlr = __get_SCTLR() | SCTLR_C_Msk;
    __set_SCTLR(sctlr);
    __ISB();
}

void bsp_dcache_disable(void)
{
    uint32_t sctlr;

    if (!prv_dcache_enabled())
    {
        return;
    }

    bsp_dcache_clean_invalidate_all();

    sctlr = __get_SCTLR() & ~SCTLR_C_Msk;
    __set_SCTLR(sctlr);
    __ISB();
}

void bsp_branch_predictor_enable(void)
{
    __set_SCTLR(__get_SCTLR() | SCTLR_Z_Msk);
    __ISB();
}

void bsp_branch_predictor_disable(void)
{
    __set_SCTLR(__get_SCTLR() & ~SCTLR_Z_Msk);
    __ISB();
}

void bsp_cache_enable(void)
{
    bsp_branch_predictor_invalidate_all();
    bsp_icache_enable();
    bsp_dcache_enable();
    bsp_branch_predictor_enable();
    __DSB();
    __ISB();
}

void bsp_cache_disable(void)
{
    bsp_dcache_disable();
    bsp_icache_disable();
    bsp_branch_predictor_disable();
    __DSB();
    __ISB();
}

void bsp_branch_predictor_invalidate_all(void)
{
    __set_BPIALL(0u);
    __DSB();
    __ISB();
}

void bsp_icache_invalidate_all(void)
{
    __set_ICIALLU(0u);
    __DSB();
    __ISB();
}

void bsp_dcache_clean_all(void)
{
    prv_dcache_op_all_levels(BSP_DCACHE_OP_CLEAN);
}

void bsp_dcache_invalidate_all(void)
{
    prv_dcache_op_all_levels(BSP_DCACHE_OP_INVALIDATE);
}

void bsp_dcache_clean_invalidate_all(void)
{
    prv_dcache_op_all_levels(BSP_DCACHE_OP_CLEAN_INVALIDATE);
}

void bsp_dcache_clean_range(uintptr_t addr, size_t len)
{
    if (len == 0u)
    {
        return;
    }

    prv_dcache_op_range(prv_align_down(addr, bsp_dcache_line_size()), addr + (uintptr_t)len, BSP_DCACHE_OP_CLEAN);
}

void bsp_dcache_invalidate_range(uintptr_t addr, size_t len)
{
    prv_dcache_op_range(addr, addr + (uintptr_t)len, BSP_DCACHE_OP_INVALIDATE);
}

void bsp_dcache_clean_invalidate_range(uintptr_t addr, size_t len)
{
    if (len == 0u)
    {
        return;
    }

    prv_dcache_op_range(prv_align_down(addr, bsp_dcache_line_size()), addr + (uintptr_t)len, BSP_DCACHE_OP_CLEAN_INVALIDATE);
}
