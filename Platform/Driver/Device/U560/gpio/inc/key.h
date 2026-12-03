/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : key.h
Description : Hardware key input handling.
History:
***************************************************************************/

#ifndef U560_KEY_H
#define U560_KEY_H

#include <stdint.h>

#include "gpio_pad.h"

/* ── Key identifiers ──────────────────────────────────────────────────── */
#define KEY_ID_POWER          0u
#define KEY_ID_FACTORY_RESET  1u
#define KEY_ID_WPS            2u
#define KEY_ID_COUNT          3u

/* ── Key events reported to registered handlers ────────────────────────
 *
 *  KEY_EVENT_SHORT        – short press (released before long-press threshold)
 *  KEY_EVENT_LONG         – long-press threshold reached (default 1.5 s for
 *                           the power key, 2 s for the factory-reset key;
 *                           per-key threshold configurable via
 *                           key_set_long_press_ms()), while still held
 *  KEY_EVENT_LONG_RELEASE – key released after a long press
 */
#define KEY_EVENT_SHORT         (1u << 0)
#define KEY_EVENT_LONG          (1u << 1)
#define KEY_EVENT_LONG_RELEASE  (1u << 2)

#define KEY_MAX_BINDINGS  16u

typedef void (*key_event_handler_t)(void *ctx);

typedef struct
{
    uint32_t raw_isr_count;
    uint32_t raw_transition_count;
    uint32_t raw_event_drop_count;
    uint32_t dispatch_post_count;
    uint32_t dispatch_execute_count;
    uint32_t dispatch_event_drop_count;
    uint32_t reconcile_sample_count;
    uint32_t stable_commit_count;
    uint32_t debounce_cancel_count;
    uint32_t raw_queue_high_watermark;
    uint32_t dispatch_queue_high_watermark;
} key_stats_t;

/* ── Public API ──────────────────────────────────────────────────────── */

/* One-time initialisation: creates the FreeRTOS queue and the low-priority
 * key_task, then registers every key declared in the s_key_hw table
 * (power + factory reset).  Safe to call multiple times (subsequent calls
 * are no-ops). */
int key_init(void);

/* Override the long-press threshold (milliseconds) for a specific key.
 * Defaults: power key = 1500 ms, factory-reset key = 2000 ms.  A zero
 * value or an out-of-range key_id is ignored. */
void key_set_long_press_ms(uint32_t key_id, uint32_t ms);

/* De-initialise a single key: disable its GPIO interrupt and clear pending
 * status at the GPIO controller.  Does NOT touch the shared GIC IRQ line
 * (other keys may still need it). */
void key_deinit(uint32_t key_id);

/* De-initialise ALL keys AND the shared GIC IRQ line.  Call this before
 * triggering a system reset (e.g. CM3 power-off / normal-boot request) so
 * the next boot starts with a clean interrupt slate. */
void key_deinit_all(void);

/* Register / unregister a (key, event → handler) binding.
 *
 * - 'key_id' : one of KEY_ID_POWER / KEY_ID_FACTORY_RESET / ...
 * - 'event'  : one of KEY_EVENT_SHORT / KEY_EVENT_LONG / KEY_EVENT_LONG_RELEASE
 * - 'handler': callback invoked from the deferred event task when 'event'
 *              fires; avoid unbounded blocking where possible
 * - 'ctx'    : opaque pointer passed through to handler
 * Returns 0 on success, negative on error. */
int  key_register_event_handler(uint32_t key_id, uint32_t event,
                                key_event_handler_t handler, void *ctx);
int  key_unregister_event_handler(uint32_t key_id, uint32_t event,
                                 key_event_handler_t handler);

uint32_t key_is_pressed(uint32_t key_id);

int key_suppress_current_press(uint32_t key_id);

void key_set_long_press_guard_ms(uint32_t key_id, uint32_t guard_ms);

int key_get_stats(key_stats_t *stats);

#endif /* U560_KEY_H */
