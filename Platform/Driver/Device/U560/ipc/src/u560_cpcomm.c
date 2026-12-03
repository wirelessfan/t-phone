/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cpcomm.c
Description : AP to CP signaling and event handling.
History:
***************************************************************************/

#include "u560_cpcomm.h"

#include "bsp_gic.h"
#include "u560_addr.h"
#include "u560_vsleep_profile.h"

/*
 * U560 v2 DTS uses `interrupts = <0x00 0x1 0x04>` for bk2fr:
 * - 0x00: GIC_SPI
 * - 0x01: SPI 1 -> GIC ID 33 after the SPI base offset
 * - 0x04: IRQ_TYPE_LEVEL_HIGH
 *
 * The shared bsp_gic_init() path now programs SPIs to:
 * - level-triggered
 * - CPU0-targeted
 * - a FreeRTOS-safe default priority band derived from the GIC priority field
 *   width and configMAX_API_CALL_INTERRUPT_PRIORITY
 *
 * Keep cpcomm on those controller defaults and only install/enable the
 * handler here.  On U560 that default band reads back as 0x90, which is high
 * enough to avoid the generic timer's 0xF0 priority starving the bk2fr
 * interrupt delivery path while still allowing FromISR APIs.
 */
#define U560_CPCOMM_MAX_LISTENERS     8u

typedef struct
{
    uint32_t mask;
    u560_cpcomm_isr_t handler;
    void *arg;
} u560_cpcomm_listener_t;

static u560_cpcomm_listener_t s_listeners[U560_CPCOMM_MAX_LISTENERS];
static uint32_t s_registered_mask;
static uint32_t s_irq_count;
static uint32_t s_raise_count;
static uint32_t s_last_status;
static uint32_t s_last_unhandled;
static int s_initialized;

static inline uint32_t prvRead32(uint32_t addr)
{
    return *(volatile uint32_t *)addr;
}

static inline void prvWrite32(uint32_t addr, uint32_t value)
{
    *(volatile uint32_t *)addr = value;
}

static void prvDataBarrier(void)
{
    __asm volatile("dmb sy" : : : "memory");
}

static void prvCpcommIrqHandler(void)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    uint32_t status = prvRead32(U560_CPCOMM_CP2AP_STATUS_REG);
    uint32_t unhandled;
    uint32_t i;

    if (status == 0u)
    {
        return;
    }

    s_irq_count++;
    s_last_status = status;

    prvWrite32(U560_CPCOMM_CP2AP_CLEAR_REG, status);
    prvDataBarrier();

    for (i = 0u; i < U560_CPCOMM_MAX_LISTENERS; i++)
    {
        uint32_t pending = status & s_listeners[i].mask;

        if ((pending != 0u) && (s_listeners[i].handler != (u560_cpcomm_isr_t)0))
        {
            if (s_listeners[i].handler(pending, s_listeners[i].arg) != pdFALSE)
            {
                xHigherPriorityTaskWoken = pdTRUE;
            }
        }
    }

    unhandled = status & ~s_registered_mask;
    if (unhandled != 0u)
    {
        s_last_unhandled = unhandled;
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

int u560_cpcomm_init(void)
{
    bsp_gic_register_handler(U560_CPCOMM_GIC_ID, prvCpcommIrqHandler);
    bsp_gic_enable(U560_CPCOMM_GIC_ID);

    s_initialized = 1;
    return 0;
}

int u560_cpcomm_register_handler(uint32_t mask, u560_cpcomm_isr_t handler, void *arg)
{
    uint32_t i;

    if ((mask == 0u) || (handler == (u560_cpcomm_isr_t)0))
    {
        return -1;
    }

    if ((s_registered_mask & mask) != 0u)
    {
        return -2;
    }

    for (i = 0u; i < U560_CPCOMM_MAX_LISTENERS; i++)
    {
        if (s_listeners[i].mask == 0u)
        {
            s_listeners[i].mask = mask;
            s_listeners[i].handler = handler;
            s_listeners[i].arg = arg;
            s_registered_mask |= mask;
            return 0;
        }
    }

    return -3;
}

void u560_cpcomm_raise(uint32_t mask)
{
    if (mask == 0u)
    {
        return;
    }

    s_raise_count++;
    u560_vsleep_profile_note_ap2cp_doorbell(mask, U560_VSLEEP_WAKE_SOURCE_CPCOMM);
    prvDataBarrier();
    prvWrite32(U560_CPCOMM_AP2CP_SET_REG, mask);
}

uint32_t u560_cpcomm_read_status(void)
{
    return prvRead32(U560_CPCOMM_CP2AP_STATUS_REG);
}

void u560_cpcomm_get_diag(u560_cpcomm_diag_t *diag)
{
    if (diag == (u560_cpcomm_diag_t *)0)
    {
        return;
    }

    diag->irq_id = U560_CPCOMM_GIC_ID;
    diag->irq_count = s_irq_count;
    diag->raise_count = s_raise_count;
    diag->last_status = s_last_status;
    diag->last_unhandled = s_last_unhandled;
    diag->priority = bsp_gic_get_priority(U560_CPCOMM_GIC_ID);
    diag->initialized = s_initialized;
}
