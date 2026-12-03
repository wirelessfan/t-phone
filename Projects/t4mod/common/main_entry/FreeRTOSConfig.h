/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : FreeRTOSConfig.h
Description : FreeRTOS kernel configuration for the U560 AP.
History:
***************************************************************************/

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

/*
 * U560 P1 (ARMv7-A, Cortex-A7) FreeRTOS configuration.
 */

/* Must be > configUNIQUE_INTERRUPT_PRIORITIES / 2 on Cortex-A ports. */
#define configMAX_API_CALL_INTERRUPT_PRIORITY         18

/* Generic timer fallback frequency if CNTFRQ is not programmed by firmware. */
#define configCPU_CLOCK_HZ                            26000000UL
#define configTICK_RATE_HZ                            ( ( TickType_t ) 1000 )

#define configUSE_PREEMPTION                          1
#define configUSE_IDLE_HOOK                           1
#define configUSE_TICK_HOOK                           0
#define configUSE_DAEMON_TASK_STARTUP_HOOK            0

#define configUSE_PORT_OPTIMISED_TASK_SELECTION       1
#define configUSE_TICKLESS_IDLE                       ENABLE_U560_SLEEP
#define configEXPECTED_IDLE_TIME_BEFORE_SLEEP         2
#define configUSE_U560_IDLE_UNCACHED_STACK            1
#define configU560_IDLE_TASK_STACK_DEPTH_WORDS        1024u

#define configMAX_PRIORITIES                          16
#define configMINIMAL_STACK_SIZE                      ( ( unsigned short ) 256 )
#define configTOTAL_HEAP_SIZE                         ( 960 * 1024 )
#define configMAX_TASK_NAME_LEN                       16
#define configUSE_16_BIT_TICKS                        0
#define configIDLE_SHOULD_YIELD                       1
#define configUSE_TIME_SLICING                        1

#define configUSE_MUTEXES                             1
#define configUSE_RECURSIVE_MUTEXES                   1
#define configUSE_COUNTING_SEMAPHORES                 1

#define configUSE_TIMERS                              1
#define configTIMER_TASK_PRIORITY                     ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                      10
#define configTIMER_TASK_STACK_DEPTH                  ( configMINIMAL_STACK_SIZE * 2 )

#define configUSE_TASK_FPU_SUPPORT                    1

#define configUSE_TRACE_FACILITY                      1
#define configGENERATE_RUN_TIME_STATS                 1
#define configUSE_STATS_FORMATTING_FUNCTIONS          1
#define configUSE_MALLOC_FAILED_HOOK                  1
#define configCOMMAND_INT_MAX_OUTPUT_SIZE             1024

/* Stack overflow detection: method 2 checks the high-water mark on every
 * context switch.  vApplicationStackOverflowHook() is defined in
 * rtos_common_hooks.c. */
#define configCHECK_FOR_STACK_OVERFLOW                2

#define INCLUDE_vTaskDelay                            1
#define INCLUDE_vTaskDelayUntil                       1
#define INCLUDE_vTaskDelete                           1
#define INCLUDE_vTaskCleanUpResources   1
#define INCLUDE_vTaskSuspend                          1
#define INCLUDE_eTaskGetState                         1
#define INCLUDE_xQueueGetMutexHolder    1
#define INCLUDE_xTaskGetIdleTaskHandle                1
#define INCLUDE_xTimerPendFunctionCall  1
#define INCLUDE_uxTaskPriorityGet                     1
#define INCLUDE_uxTaskGetStackHighWaterMark           1
#define INCLUDE_vTaskPrioritySet                      1
#define BLOCKQ_1                        1


/*
 * U560 GIC-400:
 * - Distributor:   0x65001000
 * - CPU interface: 0x65002000 (offset 0x1000 from dist base)
 */
#define configINTERRUPT_CONTROLLER_BASE_ADDRESS         ( 0x65001000UL )
#define configINTERRUPT_CONTROLLER_CPU_INTERFACE_OFFSET ( 0x00001000UL )
#define configUNIQUE_INTERRUPT_PRIORITIES               32

void vConfigureTickInterrupt(void);
#define configSETUP_TICK_INTERRUPT() vConfigureTickInterrupt()

void vClearTickInterrupt(void);
#define configCLEAR_TICK_INTERRUPT() vClearTickInterrupt()

uint32_t u560_runtime_counter_get32(void);
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()      do { } while (0)
#define portGET_RUN_TIME_COUNTER_VALUE()              u560_runtime_counter_get32()

void vAssertCalled(const char *pcFile, unsigned long ulLine);
#define configASSERT(x) if( ( x ) == 0 ) vAssertCalled( __FILE__, __LINE__ )


#endif /* FREERTOS_CONFIG_H */
