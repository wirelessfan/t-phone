/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_netbuf_budget.h
Description : Network buffer pool sizing.
History:
***************************************************************************/

#ifndef U560_NETBUF_BUDGET_H
#define U560_NETBUF_BUDGET_H

#include <stdint.h>

#include "uni_netbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uni_netbuf_class_t class_id;
    const char *name;
    uint16_t main_reserve;
    uint16_t main_soft_limit;
    uint16_t main_hard_limit;
    union
    {
        uint16_t normal_reserve;
        uint16_t fast_reserve;
    };
    union
    {
        uint16_t normal_soft_limit;
        uint16_t fast_soft_limit;
    };
    union
    {
        uint16_t normal_hard_limit;
        uint16_t fast_hard_limit;
    };
} u560_netbuf_budget_entry;

const u560_netbuf_budget_entry *u560_netbuf_budget_get(uni_netbuf_class_t class_id);
const u560_netbuf_budget_entry *u560_netbuf_budget_table(uint32_t *count);

#ifdef __cplusplus
}
#endif

#endif /* U560_NETBUF_BUDGET_H */
