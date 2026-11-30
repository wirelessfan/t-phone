#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

#define configMAX_API_CALL_INTERRUPT_PRIORITY         18
#define configCPU_CLOCK_HZ                            26000000UL
#define configTICK_RATE_HZ                            ((TickType_t)1000)

#define configUSE_PREEMPTION                          1
#define configUSE_IDLE_HOOK                           0
#define configUSE_TICK_HOOK                           0
#define configUSE_DAEMON_TASK_STARTUP_HOOK            0
#define configUSE_PORT_OPTIMISED_TASK_SELECTION       1
#define configUSE_TICKLESS_IDLE                       0

#define configMAX_PRIORITIES                          8
#define configMINIMAL_STACK_SIZE                      ((unsigned short)256)
#define configTOTAL_HEAP_SIZE                         (128 * 1024)
#define configMAX_TASK_NAME_LEN                       16
#define configUSE_16_BIT_TICKS                        0
#define configIDLE_SHOULD_YIELD                       1
#define configUSE_TIME_SLICING                        1

#define configUSE_MUTEXES                             1
#define configUSE_RECURSIVE_MUTEXES                   0
#define configUSE_COUNTING_SEMAPHORES                 0
#define configUSE_TIMERS                              0
#define configUSE_TASK_FPU_SUPPORT                    1
#define configUSE_TRACE_FACILITY                      0
#define configGENERATE_RUN_TIME_STATS                 0
#define configUSE_STATS_FORMATTING_FUNCTIONS          0
#define configUSE_MALLOC_FAILED_HOOK                  1
#define configCHECK_FOR_STACK_OVERFLOW                2

#define INCLUDE_vTaskDelay                            1
#define INCLUDE_vTaskDelayUntil                       0
#define INCLUDE_vTaskDelete                           0
#define INCLUDE_vTaskCleanUpResources                 0
#define INCLUDE_vTaskSuspend                          1
#define INCLUDE_eTaskGetState                         0
#define INCLUDE_xQueueGetMutexHolder                  0
#define INCLUDE_xTaskGetIdleTaskHandle                0
#define INCLUDE_xTimerPendFunctionCall                0
#define INCLUDE_uxTaskPriorityGet                     0
#define INCLUDE_uxTaskGetStackHighWaterMark           0
#define INCLUDE_vTaskPrioritySet                      0

#define configINTERRUPT_CONTROLLER_BASE_ADDRESS         (0x65001000UL)
#define configINTERRUPT_CONTROLLER_CPU_INTERFACE_OFFSET (0x00001000UL)
#define configUNIQUE_INTERRUPT_PRIORITIES               32

void vConfigureTickInterrupt(void);
#define configSETUP_TICK_INTERRUPT() vConfigureTickInterrupt()

void vClearTickInterrupt(void);
#define configCLEAR_TICK_INTERRUPT() vClearTickInterrupt()

void vAssertCalled(const char *pcFile, unsigned long ulLine);
#define configASSERT(x) if ((x) == 0) vAssertCalled(__FILE__, __LINE__)

#endif /* FREERTOS_CONFIG_H */
