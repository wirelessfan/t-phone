/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_lwip_init.c
Description : Initialization of the lwIP network stack.
History:
***************************************************************************/

#include "u560_lwip_init.h"

#include "FreeRTOS.h"
#include "task.h"

#include "lwip/tcpip.h"

#include <stdint.h>

static volatile uint32_t g_u560_lwip_init_state = 0U;

static void u560_lwip_init_done(void *arg)
{
    (void)arg;
    g_u560_lwip_init_state = 2U;
}

int u560_lwip_ensure_ready(void)
{
    BaseType_t need_start = pdFALSE;

    taskENTER_CRITICAL();
    if (g_u560_lwip_init_state == 0U)
    {
        g_u560_lwip_init_state = 1U;
        need_start = pdTRUE;
    }
    taskEXIT_CRITICAL();

    if (need_start != pdFALSE)
    {
        tcpip_init(u560_lwip_init_done, NULL);
    }

    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
    {
        return 0;
    }

    while (g_u560_lwip_init_state != 2U)
    {
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    return 0;
}
