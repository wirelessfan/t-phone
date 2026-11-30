#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

/*
 * Lab-only entropy hook for TLS bring-up verification.
 *
 * This is intentionally lightweight: it is good enough to exercise the Mbed
 * TLS handshake path during integration, but it must be replaced by a real
 * hardware RNG or board-specific entropy source before any production use.
 */

static uint32_t g_mbedtls_entropy_state = 0x8f3e29a1u;
static uint32_t g_mbedtls_entropy_counter = 0u;

static uint32_t prvEntropyMix32(uint32_t state, uint32_t salt)
{
    state ^= salt + 0x9e3779b9u + (state << 6) + (state >> 2);
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

int mbedtls_hardware_poll(void *data,
                          unsigned char *output,
                          size_t len,
                          size_t *olen)
{
    size_t i;
    uintptr_t stack_addr;
    uint32_t state;

    (void)data;

    if ((output == NULL) || (olen == NULL)) {
        return 0;
    }

    stack_addr = (uintptr_t)&stack_addr;
    state = g_mbedtls_entropy_state;
    state = prvEntropyMix32(state, (uint32_t)xTaskGetTickCount());
    state = prvEntropyMix32(state, (uint32_t)stack_addr);
    state = prvEntropyMix32(state, (uint32_t)(stack_addr >> 16));
    state = prvEntropyMix32(state, ++g_mbedtls_entropy_counter);

    for (i = 0; i < len; ++i) {
        if ((i & 3u) == 0u) {
            state = prvEntropyMix32(state, (uint32_t)(i + 1u));
        }
        output[i] = (unsigned char)(state >> ((i & 3u) * 8u));
    }

    g_mbedtls_entropy_state = state;
    *olen = len;
    return 0;
}
