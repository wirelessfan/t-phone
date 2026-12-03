/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_cpcomm.h
Description : AP to CP signaling and event handling.
History:
***************************************************************************/

#ifndef U560_CPCOMM_H
#define U560_CPCOMM_H

#include <stdint.h>

#include "FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef BaseType_t (*u560_cpcomm_isr_t)(uint32_t pending_mask, void *arg);

typedef struct
{
    uint32_t irq_id;
    uint32_t irq_count;
    uint32_t raise_count;
    uint32_t last_status;
    uint32_t last_unhandled;
    uint8_t priority;
    int initialized;
} u560_cpcomm_diag_t;

int u560_cpcomm_init(void);
int u560_cpcomm_register_handler(uint32_t mask, u560_cpcomm_isr_t handler, void *arg);
void u560_cpcomm_raise(uint32_t mask);
uint32_t u560_cpcomm_read_status(void);
void u560_cpcomm_get_diag(u560_cpcomm_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* U560_CPCOMM_H */
