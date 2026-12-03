/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : rtos_common_hooks.h
Description : FreeRTOS runtime hooks.
History:
***************************************************************************/

#ifndef U560_RTOS_COMMON_HOOKS_H
#define U560_RTOS_COMMON_HOOKS_H

#include "FreeRTOS.h"

typedef void (*u560_idle_hook_fn_t)(void *arg);

void u560_ap_vtickwatch_init(void);
void u560_ap_vtickwatch_enable(void);

BaseType_t u560_idle_hook_register(u560_idle_hook_fn_t fn, void *arg);
BaseType_t u560_idle_hook_unregister(u560_idle_hook_fn_t fn, void *arg);
void u560_idle_hook_sanitize(void);

#endif /* U560_RTOS_COMMON_HOOKS_H */
