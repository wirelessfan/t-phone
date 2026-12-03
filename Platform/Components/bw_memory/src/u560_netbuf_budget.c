/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_netbuf_budget.c
Description : Network buffer pool sizing.
History:
***************************************************************************/

#include "u560_netbuf_budget.h"

static const u560_netbuf_budget_entry g_u560_netbuf_budget_table[UNI_NETBUF_CLASS_COUNT] =
{
    {
        UNI_NETBUF_CLASS_RX_POSTED,
        "rx_posted",
        96U,
        160U,
        224U,
        .normal_reserve = 0U,
        .normal_soft_limit = 0U,
        .normal_hard_limit = 0U,
    },
    {
        UNI_NETBUF_CLASS_FAST_FORWARD,
        "fast_forward",
        192U,
        320U,
        384U,
        .normal_reserve = 16U,
        .normal_soft_limit = 40U,
        .normal_hard_limit = 56U,
    },
    {
        UNI_NETBUF_CLASS_NORMAL_DATA,
        "normal_data",
        96U,
        224U,
        320U,
        .normal_reserve = 0U,
        .normal_soft_limit = 0U,
        .normal_hard_limit = 0U,
    },
    {
        UNI_NETBUF_CLASS_CONTROL_CRITICAL,
        "control_critical",
        24U,
        48U,
        64U,
        .normal_reserve = 4U,
        .normal_soft_limit = 8U,
        .normal_hard_limit = 12U,
    },
};

const u560_netbuf_budget_entry *u560_netbuf_budget_get(uni_netbuf_class_t class_id)
{
    if ((uint32_t)class_id >= (uint32_t)UNI_NETBUF_CLASS_COUNT)
    {
        return 0;
    }

    return &g_u560_netbuf_budget_table[class_id];
}

const u560_netbuf_budget_entry *u560_netbuf_budget_table(uint32_t *count)
{
    if (count != 0)
    {
        *count = (uint32_t)UNI_NETBUF_CLASS_COUNT;
    }

    return g_u560_netbuf_budget_table;
}
