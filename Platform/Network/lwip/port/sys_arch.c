/**
 * @file
 * FreeRTOS port implementation for lwIP
 * 
 * This file implements the OS abstraction layer for lwIP using FreeRTOS.
 */

#include "lwip/opt.h"
#include "lwip/sys.h"
#include "lwip/stats.h"
#include "arch/sys_arch.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

/*---------------------------------------------------------------------------*
 * Time functions
 *---------------------------------------------------------------------------*/

/**
 * Get current system time in milliseconds
 * @return Current system time in milliseconds
 */
u32_t sys_now(void)
{
    return (u32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

/*---------------------------------------------------------------------------*
 * Critical section protection
 *---------------------------------------------------------------------------*/

/**
 * Protect critical sections (disable interrupts)
 * @return Previous protection state
 */
sys_prot_t sys_arch_protect(void)
{
    taskENTER_CRITICAL();
    return 0;
}

/**
 * Unprotect critical sections (restore interrupts)
 * @param pval Previous protection state (unused)
 */
void sys_arch_unprotect(sys_prot_t pval)
{
    (void)pval;
    taskEXIT_CRITICAL();
}

/*---------------------------------------------------------------------------*
 * Semaphore functions
 *---------------------------------------------------------------------------*/

/**
 * Create a new semaphore
 * @param sem Pointer to semaphore structure
 * @param count Initial semaphore count
 * @return ERR_OK on success, ERR_MEM on failure
 */
err_t sys_sem_new(sys_sem_t *sem, u8_t count)
{
    if (sem == NULL) {
        return ERR_ARG;
    }

    *sem = xSemaphoreCreateCounting(255, count);
    
    if (*sem == SYS_SEM_NULL) {
#if SYS_STATS
        ++lwip_stats.sys.sem.err;
#endif
        return ERR_MEM;
    }

#if SYS_STATS
    ++lwip_stats.sys.sem.used;
    if (lwip_stats.sys.sem.max < lwip_stats.sys.sem.used) {
        lwip_stats.sys.sem.max = lwip_stats.sys.sem.used;
    }
#endif

    return ERR_OK;
}

/**
 * Free a semaphore
 * @param sem Pointer to semaphore structure
 */
void sys_sem_free(sys_sem_t *sem)
{
    if ((sem != NULL) && (*sem != SYS_SEM_NULL)) {
#if SYS_STATS
        --lwip_stats.sys.sem.used;
#endif
        vSemaphoreDelete(*sem);
        *sem = SYS_SEM_NULL;
    }
}

/**
 * Signal a semaphore
 * @param sem Pointer to semaphore structure
 */
void sys_sem_signal(sys_sem_t *sem)
{
    if ((sem != NULL) && (*sem != SYS_SEM_NULL)) {
        xSemaphoreGive(*sem);
    }
}

/**
 * Wait for a semaphore with timeout
 * @param sem Pointer to semaphore structure
 * @param timeout Timeout in milliseconds (0 = wait forever)
 * @return Number of milliseconds spent waiting, or SYS_ARCH_TIMEOUT on timeout
 */
u32_t sys_arch_sem_wait(sys_sem_t *sem, u32_t timeout)
{
    TickType_t start_time, end_time, wait_ticks;
    BaseType_t ret;

    if ((sem == NULL) || (*sem == SYS_SEM_NULL)) {
        return SYS_ARCH_TIMEOUT;
    }

    start_time = xTaskGetTickCount();

    if (timeout == 0) {
        /* Wait forever */
        wait_ticks = portMAX_DELAY;
    } else {
        /* Convert milliseconds to ticks */
        wait_ticks = timeout / portTICK_PERIOD_MS;
        if (wait_ticks == 0) {
            wait_ticks = 1;
        }
    }

    ret = xSemaphoreTake(*sem, wait_ticks);

    if (ret == pdFALSE) {
        return SYS_ARCH_TIMEOUT;
    }

    end_time = xTaskGetTickCount();
    return (u32_t)((end_time - start_time) * portTICK_PERIOD_MS);
}

/*---------------------------------------------------------------------------*
 * Mutex functions
 *---------------------------------------------------------------------------*/

/**
 * Create a new mutex
 * @param mutex Pointer to mutex structure
 * @return ERR_OK on success, ERR_MEM on failure
 */
err_t sys_mutex_new(sys_mutex_t *mutex)
{
    if (mutex == NULL) {
        return ERR_ARG;
    }

    *mutex = xSemaphoreCreateMutex();
    
    if (*mutex == SYS_MUTEX_NULL) {
#if SYS_STATS
        ++lwip_stats.sys.mutex.err;
#endif
        return ERR_MEM;
    }

#if SYS_STATS
    ++lwip_stats.sys.mutex.used;
    if (lwip_stats.sys.mutex.max < lwip_stats.sys.mutex.used) {
        lwip_stats.sys.mutex.max = lwip_stats.sys.mutex.used;
    }
#endif

    return ERR_OK;
}

/**
 * Free a mutex
 * @param mutex Pointer to mutex structure
 */
void sys_mutex_free(sys_mutex_t *mutex)
{
    if ((mutex != NULL) && (*mutex != SYS_MUTEX_NULL)) {
#if SYS_STATS
        --lwip_stats.sys.mutex.used;
#endif
        vSemaphoreDelete(*mutex);
        *mutex = SYS_MUTEX_NULL;
    }
}

/**
 * Lock a mutex
 * @param mutex Pointer to mutex structure
 */
void sys_mutex_lock(sys_mutex_t *mutex)
{
    if ((mutex != NULL) && (*mutex != SYS_MUTEX_NULL)) {
        xSemaphoreTake(*mutex, portMAX_DELAY);
    }
}

/**
 * Unlock a mutex
 * @param mutex Pointer to mutex structure
 */
void sys_mutex_unlock(sys_mutex_t *mutex)
{
    if ((mutex != NULL) && (*mutex != SYS_MUTEX_NULL)) {
        xSemaphoreGive(*mutex);
    }
}

/*---------------------------------------------------------------------------*
 * Mailbox (message queue) functions
 *---------------------------------------------------------------------------*/

/**
 * Create a new mailbox
 * @param mbox Pointer to mailbox structure
 * @param size Maximum number of messages in mailbox
 * @return ERR_OK on success, ERR_MEM on failure
 */
err_t sys_mbox_new(sys_mbox_t *mbox, int size)
{
    if (mbox == NULL) {
        return ERR_ARG;
    }

    /* Use default size if not specified */
    if (size <= 0) {
        size = 10;  /* Default mailbox size */
    }

    *mbox = xQueueCreate(size, sizeof(void *));
    
    if (*mbox == SYS_MBOX_NULL) {
#if SYS_STATS
        ++lwip_stats.sys.mbox.err;
#endif
        return ERR_MEM;
    }

#if SYS_STATS
    ++lwip_stats.sys.mbox.used;
    if (lwip_stats.sys.mbox.max < lwip_stats.sys.mbox.used) {
        lwip_stats.sys.mbox.max = lwip_stats.sys.mbox.used;
    }
#endif

    return ERR_OK;
}

/**
 * Free a mailbox
 * @param mbox Pointer to mailbox structure
 */
void sys_mbox_free(sys_mbox_t *mbox)
{
    if ((mbox != NULL) && (*mbox != SYS_MBOX_NULL)) {
#if SYS_STATS
        --lwip_stats.sys.mbox.used;
#endif
        vQueueDelete(*mbox);
        *mbox = SYS_MBOX_NULL;
    }
}

/**
 * Post a message to a mailbox (blocking)
 * @param mbox Pointer to mailbox structure
 * @param msg Message to post
 */
void sys_mbox_post(sys_mbox_t *mbox, void *msg)
{
    if ((mbox != NULL) && (*mbox != SYS_MBOX_NULL)) {
        while (xQueueSend(*mbox, &msg, portMAX_DELAY) != pdTRUE) {
            /* Wait until space is available */
        }
    }
}

/**
 * Try to post a message to a mailbox (non-blocking)
 * @param mbox Pointer to mailbox structure
 * @param msg Message to post
 * @return ERR_OK on success, ERR_MEM if mailbox is full
 */
err_t sys_mbox_trypost(sys_mbox_t *mbox, void *msg)
{
    if ((mbox == NULL) || (*mbox == SYS_MBOX_NULL)) {
        return ERR_ARG;
    }

    if (xQueueSend(*mbox, &msg, 0) == pdTRUE) {
        return ERR_OK;
    } else {
        return ERR_MEM;
    }
}

/**
 * Try to post a message to a mailbox from ISR
 * @param mbox Pointer to mailbox structure
 * @param msg Message to post
 * @return ERR_OK on success, ERR_MEM if mailbox is full
 */
err_t sys_mbox_trypost_fromisr(sys_mbox_t *mbox, void *msg)
{
    BaseType_t higher_priority_task_woken = pdFALSE;
    
    if ((mbox == NULL) || (*mbox == SYS_MBOX_NULL)) {
        return ERR_ARG;
    }

    if (xQueueSendFromISR(*mbox, &msg, &higher_priority_task_woken) == pdTRUE) {
        portYIELD_FROM_ISR(higher_priority_task_woken);
        return ERR_OK;
    } else {
        return ERR_MEM;
    }
}

/**
 * Fetch a message from a mailbox with timeout
 * @param mbox Pointer to mailbox structure
 * @param msg Pointer to store received message
 * @param timeout Timeout in milliseconds (0 = wait forever)
 * @return Number of milliseconds spent waiting, or SYS_ARCH_TIMEOUT on timeout
 */
u32_t sys_arch_mbox_fetch(sys_mbox_t *mbox, void **msg, u32_t timeout)
{
    TickType_t start_time, end_time, wait_ticks;
    void *msg_tmp;
    BaseType_t ret;

    if ((mbox == NULL) || (*mbox == SYS_MBOX_NULL)) {
        return SYS_ARCH_TIMEOUT;
    }

    start_time = xTaskGetTickCount();

    if (timeout == 0) {
        /* Wait forever */
        wait_ticks = portMAX_DELAY;
    } else {
        /* Convert milliseconds to ticks */
        wait_ticks = timeout / portTICK_PERIOD_MS;
        if (wait_ticks == 0) {
            wait_ticks = 1;
        }
    }

    ret = xQueueReceive(*mbox, &msg_tmp, wait_ticks);

    if (ret == pdFALSE) {
        return SYS_ARCH_TIMEOUT;
    }

    if (msg != NULL) {
        *msg = msg_tmp;
    }

    end_time = xTaskGetTickCount();
    return (u32_t)((end_time - start_time) * portTICK_PERIOD_MS);
}

/**
 * Try to fetch a message from a mailbox (non-blocking)
 * @param mbox Pointer to mailbox structure
 * @param msg Pointer to store received message
 * @return Number of milliseconds spent waiting (0), or SYS_ARCH_TIMEOUT if no message
 */
u32_t sys_arch_mbox_tryfetch(sys_mbox_t *mbox, void **msg)
{
    void *msg_tmp;

    if ((mbox == NULL) || (*mbox == SYS_MBOX_NULL)) {
        return SYS_ARCH_TIMEOUT;
    }

    if (xQueueReceive(*mbox, &msg_tmp, 0) == pdTRUE) {
        if (msg != NULL) {
            *msg = msg_tmp;
        }
        return 0;
    } else {
        return SYS_ARCH_TIMEOUT;
    }
}

/**
 * Check if a mailbox is valid
 * @param mbox Pointer to mailbox
 * @return 1 if valid, 0 otherwise
 */
int sys_mbox_valid(sys_mbox_t *mbox)
{
    if (mbox == NULL || *mbox == NULL) {
        return 0;
    }
    return 1;
}

/**
 * Check if a semaphore is valid
 * @param sem Pointer to semaphore
 * @return 1 if valid, 0 otherwise
 */
int sys_sem_valid(sys_sem_t *sem)
{
    if (sem == NULL || *sem == SYS_SEM_NULL) {
        return 0;
    }
    return 1;
}

/**
 * Invalidate a semaphore
 * @param sem Pointer to semaphore
 */
void sys_sem_set_invalid(sys_sem_t *sem)
{
    if (sem != NULL) {
        *sem = SYS_SEM_NULL;
    }
}

/**
 * Invalidate a mailbox
 * @param mbox Pointer to mailbox
 */
void sys_mbox_set_invalid(sys_mbox_t *mbox)
{
    if (mbox != NULL) {
        *mbox = SYS_MBOX_NULL;
    }
}

/*---------------------------------------------------------------------------*
 * Thread functions
 *---------------------------------------------------------------------------*/

/**
 * Create a new thread
 * @param name Thread name
 * @param thread Thread function
 * @param arg Argument to pass to thread function
 * @param stacksize Stack size in bytes
 * @param prio Thread priority
 * @return Thread handle
 */
sys_thread_t sys_thread_new(const char *name, lwip_thread_fn thread, void *arg, int stacksize, int prio)
{
    TaskHandle_t task_handle = NULL;
    BaseType_t ret;

    /* Use default values if not specified */
    if (stacksize <= 0) {
        stacksize = 512;  /* Default stack size in words */
    }
    if (prio <= 0) {
        prio = (tskIDLE_PRIORITY + 1);  /* Default priority */
    }

    /* Create FreeRTOS task */
    ret = xTaskCreate((TaskFunction_t)thread, name, stacksize, arg, prio, &task_handle);

    if (ret != pdPASS) {
        return SYS_THREAD_NULL;
    }

    return task_handle;
}

/*---------------------------------------------------------------------------*
 * Initialization
 *---------------------------------------------------------------------------*/

/**
 * Initialize the sys_arch layer
 * Called before any other sys_arch function
 */
void sys_init(void)
{
    /* No initialization needed for FreeRTOS port */
}
