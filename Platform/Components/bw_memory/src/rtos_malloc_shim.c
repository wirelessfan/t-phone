/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : rtos_malloc_shim.c
Description : C library allocation wrappers for the RTOS heap.
History:
***************************************************************************/

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <reent.h>

#include "FreeRTOS.h"
#include "portable.h"
#include "task.h"
#include "bsp_uart.h"

#define U560_RTOS_MALLOC_MAGIC 0x554d414cUL

typedef struct
{
    size_t size;
    uint32_t magic;
} u560_malloc_header_fields_t;

typedef union
{
    u560_malloc_header_fields_t fields;
    size_t align_size;
    void *align_ptr;
} u560_malloc_header_t;

static uint32_t s_malloc_fail_count;

static size_t u560_malloc_copy_len(size_t a, size_t b)
{
    return (a < b) ? a : b;
}

static int u560_malloc_add_overflow(size_t a, size_t b, size_t *result)
{
    if (result == NULL)
    {
        return 1;
    }

    if (a > (SIZE_MAX - b))
    {
        return 1;
    }

    *result = a + b;
    return 0;
}

static int u560_malloc_mul_overflow(size_t a, size_t b, size_t *result)
{
    if (result == NULL)
    {
        return 1;
    }

    if (a != 0u && b > (SIZE_MAX / a))
    {
        return 1;
    }

    *result = a * b;
    return 0;
}

static u560_malloc_header_t *u560_malloc_get_header(void *ptr)
{
    u560_malloc_header_t *header;

    if (ptr == NULL)
    {
        return NULL;
    }

    header = ((u560_malloc_header_t *)ptr) - 1;
    configASSERT(header->fields.magic == U560_RTOS_MALLOC_MAGIC);
    return header;
}

static void u560_malloc_set_errno(struct _reent *r, int err)
{
    if (r != NULL)
    {
        r->_errno = err;
    }
}

static void *u560_rtos_malloc_internal(size_t size, struct _reent *r)
{
    size_t alloc_size;
    u560_malloc_header_t *header;

    if (u560_malloc_add_overflow(sizeof(*header), size, &alloc_size) != 0)
    {
        errno = ENOMEM;
        u560_malloc_set_errno(r, ENOMEM);
        return NULL;
    }

    header = (u560_malloc_header_t *)pvPortMalloc(alloc_size);
    if (header == NULL)
    {
        errno = ENOMEM;
        u560_malloc_set_errno(r, ENOMEM);
        return NULL;
    }

    header->fields.size = size;
    header->fields.magic = U560_RTOS_MALLOC_MAGIC;
    return (void *)(header + 1);
}

static void u560_rtos_free_internal(void *ptr)
{
    u560_malloc_header_t *header;

    if (ptr == NULL)
    {
        return;
    }

    header = u560_malloc_get_header(ptr);
    header->fields.magic = 0u;
    vPortFree(header);
}

static void *u560_rtos_calloc_internal(size_t count, size_t size, struct _reent *r)
{
    size_t total_size;
    void *ptr;

    if (u560_malloc_mul_overflow(count, size, &total_size) != 0)
    {
        errno = ENOMEM;
        u560_malloc_set_errno(r, ENOMEM);
        return NULL;
    }

    ptr = u560_rtos_malloc_internal(total_size, r);
    if (ptr != NULL)
    {
        memset(ptr, 0, total_size);
    }
    return ptr;
}

static void *u560_rtos_realloc_internal(void *ptr, size_t size, struct _reent *r)
{
    u560_malloc_header_t *header;
    void *new_ptr;

    if (ptr == NULL)
    {
        return u560_rtos_malloc_internal(size, r);
    }

    if (size == 0u)
    {
        u560_rtos_free_internal(ptr);
        return NULL;
    }

    header = u560_malloc_get_header(ptr);
    if (header->fields.size == size)
    {
        return ptr;
    }

    new_ptr = u560_rtos_malloc_internal(size, r);
    if (new_ptr == NULL)
    {
        return NULL;
    }

    memcpy(new_ptr, ptr, u560_malloc_copy_len(header->fields.size, size));
    u560_rtos_free_internal(ptr);
    return new_ptr;
}

void *malloc(size_t size)
{
    return u560_rtos_malloc_internal(size, NULL);
}

void free(void *ptr)
{
    u560_rtos_free_internal(ptr);
}

void *calloc(size_t count, size_t size)
{
    return u560_rtos_calloc_internal(count, size, NULL);
}

void *realloc(void *ptr, size_t size)
{
    return u560_rtos_realloc_internal(ptr, size, NULL);
}

void *_malloc_r(struct _reent *r, size_t size)
{
    return u560_rtos_malloc_internal(size, r);
}

void _free_r(struct _reent *r, void *ptr)
{
    (void)r;
    u560_rtos_free_internal(ptr);
}

void *_calloc_r(struct _reent *r, size_t count, size_t size)
{
    return u560_rtos_calloc_internal(count, size, r);
}

void *_realloc_r(struct _reent *r, void *ptr, size_t size)
{
    return u560_rtos_realloc_internal(ptr, size, r);
}

void vApplicationMallocFailedHook(void)
{
    char msg[128];
    uint32_t fail_count;

    taskENTER_CRITICAL();
    fail_count = ++s_malloc_fail_count;
    taskEXIT_CRITICAL();

    /* Keep the allocation path non-blocking and avoid flooding the UART. */
    if ((fail_count & (fail_count - 1u)) == 0u)
    {
        (void)snprintf(msg,
                       sizeof(msg),
                       "rtos: malloc failed count=%lu free_heap=%lu min_ever=%lu, request dropped\r\n",
                       (unsigned long)fail_count,
                       (unsigned long)xPortGetFreeHeapSize(),
                       (unsigned long)xPortGetMinimumEverFreeHeapSize());
        bsp_uart_write_raw(msg, (int)strlen(msg));
    }
}
