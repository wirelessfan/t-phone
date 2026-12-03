/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : irq_ctrl_adapter.c
Description : CMSIS interrupt control adapter for the board GIC.
History:
***************************************************************************/

/**
 * @file  irq_ctrl_adapter.c
 * @brief Maps CMSIS irq_ctrl.h API (IRQ_Enable / IRQ_Disable /
 *        IRQ_RegisterCallBack) to the project's bsp_gic implementation.
 *
 * irq_ctrl_gic.c cannot be compiled directly because it requires a device
 * header that defines IRQn_Type.  This thin adapter avoids that dependency
 * while satisfying the undefined-reference linker errors from dw_spi.c and
 * dw_spi_dev.c.
 */

#include "bsp_gic.h"
#include "irq_ctrl.h"

int32_t IRQ_Enable(IRQn_ID_t irqn)
{
    if (irqn < 0)
        return -1;
    bsp_gic_enable((uint32_t)irqn);
    return 0;
}

int32_t IRQ_Disable(IRQn_ID_t irqn)
{
    if (irqn < 0)
        return -1;
    bsp_gic_disable((uint32_t)irqn);
    return 0;
}

void IRQ_RegisterCallBack(IRQn_ID_t irqn, IRQHandler_t cb)
{
    if (irqn >= 0)
        bsp_gic_register_handler((uint32_t)irqn, (bsp_isr_t)cb);
}

void IRQ_DeRegister(IRQn_ID_t irqn)
{
    if (irqn >= 0)
        bsp_gic_register_handler((uint32_t)irqn, (bsp_isr_t)0);
}
