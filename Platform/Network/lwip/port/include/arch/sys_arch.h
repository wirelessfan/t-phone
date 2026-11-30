/**
 * @file
 * OS abstraction layer for lwIP
 * 
 * This file provides the OS abstraction layer interface for lwIP with FreeRTOS.
 */

#ifndef LWIP_ARCH_SYS_ARCH_H
#define LWIP_ARCH_SYS_ARCH_H

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

/* FreeRTOS type definitions for lwIP */
typedef SemaphoreHandle_t sys_sem_t;
typedef SemaphoreHandle_t sys_mutex_t;
typedef QueueHandle_t sys_mbox_t;
typedef TaskHandle_t sys_thread_t;

/* Protection type for critical sections */
typedef UBaseType_t sys_prot_t;

/* NULL handle definitions */
#define SYS_MBOX_NULL   ((QueueHandle_t)NULL)
#define SYS_SEM_NULL    ((SemaphoreHandle_t)NULL)
#define SYS_MUTEX_NULL  ((SemaphoreHandle_t)NULL)
#define SYS_THREAD_NULL ((TaskHandle_t)NULL)

#endif /* LWIP_ARCH_SYS_ARCH_H */
