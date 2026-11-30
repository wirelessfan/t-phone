#include "FreeRTOS.h"
#include "portable.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

void *mbedtls_platform_calloc(size_t n, size_t size)
{
    size_t total;
    void *ptr;

    if ((n == 0U) || (size == 0U)) {
        return NULL;
    }

    if (n > (SIZE_MAX / size)) {
        return NULL;
    }

    total = n * size;
    ptr = pvPortMalloc(total);
    if (ptr != NULL) {
        memset(ptr, 0, total);
    }

    return ptr;
}

void mbedtls_platform_free(void *ptr)
{
    if (ptr != NULL) {
        vPortFree(ptr);
    }
}
