/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : key.c
Description : Hardware key input handling.
History:
***************************************************************************/

#include <stdbool.h>
#include "basic_io.h"
#include "armv7_system.h"
#include "bsp_gic.h"
#include "key.h"

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

/* ── Driver-wide constants ─────────────────────────────────────────── */
#define KEY_SW_DEBOUNCE_MS         50u
#define KEY_LONG_PRESS_MS          1500u   /* power key default */
#define KEY_FACTORY_LONG_PRESS_MS  2000u   /* factory-reset key: 2s long press */
#define KEY_TASK_PRIORITY          4u
#define KEY_TASK_STACK_DEPTH       (configMINIMAL_STACK_SIZE * 4u)
#define KEY_QUEUE_LENGTH           16u
#define KEY_DISPATCH_QUEUE_LENGTH  16u
#define KEY_DISPATCH_TASK_PRIORITY 4u
#define KEY_DISPATCH_TASK_STACK_DEPTH (configMINIMAL_STACK_SIZE * 4u)
#define KEY_POLL_INTERVAL_MS       10u

/*
 * Key detection mode — choose ONE:
 * - Polling: poll every key's pin level every KEY_POLL_INTERVAL_MS.  Use
 *   this when the GPIO edge interrupt is unreliable (e.g. CP core also
 *   configures the shared GPIO controller, causing contention).
 * - Interrupt mode: rely on the GPIO edge interrupt delivered via
 *   GIC SPI 92.  A reconcile pass still runs every KEY_POLL_INTERVAL_MS
 *   to recover from a missed release edge.
 */
/* #define KEY_USE_POLLING */

/* ── Per-key hardware descriptors ──────────────────────────────────────
 * All keys share the same GPIO controller (and therefore the same GIC SPI),
 * but each has its own io_num (pad) / gpio_num (controller pin) pair and
 * its own electrical characteristics:
 *   - pull         : pad pull resistor to apply (GPIO_PULL_UP / _DOWN / _NONE)
 *   - active_level : pin level while the key is held down (0 = active-low,
 *                    1 = active-high).  ISR / polling / init all use this
 *                    field instead of hard-coding a polarity, so a new key
 *                    with the opposite polarity just fills in two numbers.
 * To add a new key, append a new entry here and bump KEY_ID_COUNT in
 * key.h — no other static state needs changing. */
#ifndef KEY_POWER_IO
#define KEY_POWER_IO                  26u
#endif
#ifndef KEY_POWER_GPIO_NUM
#define KEY_POWER_GPIO_NUM            24u
#endif
#ifndef KEY_FACTORY_RESET_IO
#define KEY_FACTORY_RESET_IO          60u
#endif
#ifndef KEY_FACTORY_RESET_GPIO_NUM
#define KEY_FACTORY_RESET_GPIO_NUM    52u
#endif
/* Electrical characteristics are overridable per product too: EVB has a
 * pull-down / active-high factory key, L818 uses pull-up / active-low. */
#ifndef KEY_FACTORY_RESET_PULL
#define KEY_FACTORY_RESET_PULL        GPIO_PULL_DOWN
#endif
#ifndef KEY_FACTORY_RESET_ACTIVE_LEVEL
#define KEY_FACTORY_RESET_ACTIVE_LEVEL 1u
#endif

#ifndef KEY_WPS_IO
#define KEY_WPS_IO                  0u
#endif
#ifndef KEY_WPS_GPIO_NUM
#define KEY_WPS_GPIO_NUM            0u
#endif
#ifndef KEY_WPS_PULL
#define KEY_WPS_PULL                GPIO_PULL_UP
#endif
#ifndef KEY_WPS_ACTIVE_LEVEL
#define KEY_WPS_ACTIVE_LEVEL        0u
#endif

typedef struct
{
    uint32_t io_num;
    uint32_t gpio_num;
    uint32_t pull;          /* GPIO_PULL_UP / GPIO_PULL_DOWN / GPIO_NO_PDPU */
    uint32_t active_level;  /* pin level when pressed: 0 or 1 */
} key_hw_t;

static const key_hw_t s_key_hw[KEY_ID_COUNT] =
{
    /* Power key: default high (pull-up), pressed = low. */
    [KEY_ID_POWER]         = { .io_num = KEY_POWER_IO,
                               .gpio_num = KEY_POWER_GPIO_NUM,
                               .pull = GPIO_PULL_UP,   .active_level = 0u },
    /* Factory-reset key: EVB default low (pull-down), pressed = high;
     * L818/QR803: pull-up, active-low. */
    [KEY_ID_FACTORY_RESET] = { .io_num = KEY_FACTORY_RESET_IO,
                               .gpio_num = KEY_FACTORY_RESET_GPIO_NUM,
                               .pull = KEY_FACTORY_RESET_PULL,
                               .active_level = KEY_FACTORY_RESET_ACTIVE_LEVEL },
    /* WPS key: optional (io_num == 0 => not fitted on this board). */
    [KEY_ID_WPS]           = { .io_num = KEY_WPS_IO,
                               .gpio_num = KEY_WPS_GPIO_NUM,
                               .pull = KEY_WPS_PULL,
                               .active_level = KEY_WPS_ACTIVE_LEVEL },
};

/* A key slot is live only when its pad number is non-zero. */
static bool key_hw_valid(uint32_t key_id)
{
    return (key_id < KEY_ID_COUNT) && (s_key_hw[key_id].io_num != 0u);
}

/* ── GIC helpers (used by key_deinit_all) ────────────────────────────── */
#define KEY_GIC_IRQ              U560_GPIO_CONTROLLER_IRQn
#define KEY_GIC_IRQ_BANK         (KEY_GIC_IRQ / 32u)
#define KEY_GIC_IRQ_BIT          (1u << (KEY_GIC_IRQ % 32u))
#define KEY_GICD_ICPENDR_ADDR    (0x65001000u + 0x280u + (KEY_GIC_IRQ_BANK * 4u))

/* ── Raw event types (ISR → queue) ──────────────────────────────────── */
#define KEY_RAW_PRESS    0u
#define KEY_RAW_RELEASE  1u

typedef struct
{
    uint32_t   key_id;
    uint32_t   type;
    TickType_t tick;
} key_raw_event_t;

/* ── Event → handler binding ─────────────────────────────────────────── */
typedef struct
{
    uint32_t             key_id;
    uint32_t             event;
    key_event_handler_t  handler;
    void                *ctx;
} key_binding_t;

typedef struct
{
    uint32_t key_id;
    uint32_t event;
    uint32_t binding_generation;
} key_dispatch_event_t;

/* ── ISR-level state (per key, accessed from ISR) ───────────────────── */
typedef struct
{
    volatile uint32_t   raw_active;
} key_isr_state_t;

/* ── Task-level state (per key) ──────────────────────────────────────── */
typedef struct
{
    bool       pressed;
    bool       long_reported;
    TickType_t press_tick;
    uint32_t   long_press_ms;
    TickType_t long_press_guard_until;
    bool       debounce_pending;
    bool       debounce_level;
    TickType_t debounce_since_tick;
    bool       suppress_until_release;
    bool       long_press_guarded;
    bool       long_press_ignored;
#ifdef KEY_USE_POLLING
    TickType_t debounce_tick;
#endif
} key_task_state_t;

/* ── Driver-global state ─────────────────────────────────────────────── */
static key_binding_t      s_bindings[KEY_MAX_BINDINGS];
static uint32_t           s_binding_count;

static key_isr_state_t    s_isr[KEY_ID_COUNT];
static key_task_state_t   s_task_state[KEY_ID_COUNT];

static QueueHandle_t      s_key_queue;
static QueueHandle_t      s_dispatch_queue;
static TaskHandle_t       s_key_task_handle;
static TaskHandle_t       s_dispatch_task_handle;
static volatile bool      s_gic_registered;
static volatile key_stats_t s_stats;
static uint32_t           s_binding_generation;
static uint32_t           s_raw_drop_reported;
static uint32_t           s_dispatch_drop_reported;
static uint32_t           s_initialized;

/* ── Helpers ─────────────────────────────────────────────────────────── */

static TickType_t key_ms_to_ticks(uint32_t timeout_ms)
{
    TickType_t ticks = pdMS_TO_TICKS(timeout_ms);
    return ((timeout_ms != 0u) && (ticks == 0u)) ? 1u : ticks;
}

static const char *key_event_name(uint32_t event)
{
    switch (event)
    {
    case KEY_EVENT_SHORT:        return "SHORT";
    case KEY_EVENT_LONG:         return "LONG";
    case KEY_EVENT_LONG_RELEASE: return "LONG_RELEASE";
    default:                     return "?";
    }
}

static const char *key_id_name(uint32_t id)
{
    switch (id)
    {
    case KEY_ID_POWER:          return "PWR";
    case KEY_ID_FACTORY_RESET:  return "FAC";
    case KEY_ID_WPS:            return "WPS";
    default:                    return "?";
    }
}

static void key_dispatch_event(const key_dispatch_event_t *dispatch)
{
    key_binding_t calls[KEY_MAX_BINDINGS];
    uint32_t call_count = 0u;
    uint32_t i;

    io_printf("Key[%s]: event %s\r\n",
              key_id_name(dispatch->key_id), key_event_name(dispatch->event));

    taskENTER_CRITICAL();
    if (dispatch->binding_generation != s_binding_generation)
    {
        taskEXIT_CRITICAL();
        s_stats.dispatch_event_drop_count++;
        return;
    }
    for (i = 0u; i < s_binding_count; i++)
    {
        if ((s_bindings[i].key_id == dispatch->key_id) &&
            (s_bindings[i].event == dispatch->event) &&
            (s_bindings[i].handler != (key_event_handler_t)0))
        {
            calls[call_count++] = s_bindings[i];
        }
    }
    taskEXIT_CRITICAL();

    for (i = 0u; i < call_count; i++)
    {
        calls[i].handler(calls[i].ctx);
    }
    s_stats.dispatch_execute_count++;
}

static void key_post_dispatch_event(uint32_t key_id, uint32_t event)
{
    key_dispatch_event_t dispatch = { key_id, event, 0u };

    taskENTER_CRITICAL();
    dispatch.binding_generation = s_binding_generation;
    taskEXIT_CRITICAL();

    if (xQueueSendToBack(s_dispatch_queue, &dispatch, 0u) != pdPASS)
    {
        s_stats.dispatch_event_drop_count++;
        return;
    }

    s_stats.dispatch_post_count++;
    {
        UBaseType_t waiting = uxQueueMessagesWaiting(s_dispatch_queue);
        if ((uint32_t)waiting > s_stats.dispatch_queue_high_watermark)
        {
            s_stats.dispatch_queue_high_watermark = (uint32_t)waiting;
        }
    }
}

/* ── ISR ───────────────────────────────────────────────────────────────
 * Registered once per key via GpioPs_RegisterIrq; the GPIO controller
 * dispatches to us with the gpio_num and the private_data we registered
 * (which we use to carry the key_id, avoiding a linear lookup). */
static void key_irq_handler(uint32_t gpio_num, void *data)
{
    uint32_t         key_id = (uint32_t)(uintptr_t)data;
    TickType_t       now = xTaskGetTickCountFromISR();
    uint32_t         level;
    uint32_t         raw_active;
    key_isr_state_t *state;

    (void)gpio_num;

    if (key_id >= KEY_ID_COUNT)
    {
        return;
    }
    s_stats.raw_isr_count++;
    state = &s_isr[key_id];

    level = GpioPs_ReadPin(s_key_hw[key_id].gpio_num);
    raw_active = (level == s_key_hw[key_id].active_level) ? 1u : 0u;

    if (raw_active != state->raw_active)
    {
        key_raw_event_t evt = {
            key_id,
            raw_active ? KEY_RAW_PRESS : KEY_RAW_RELEASE,
            now
        };
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;

        state->raw_active = raw_active;
        s_stats.raw_transition_count++;
        if (xQueueSendToBackFromISR(s_key_queue, &evt,
                                    &xHigherPriorityTaskWoken) != pdPASS)
        {
            s_stats.raw_event_drop_count++;
        }
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

static void key_dispatch_task(void *arg)
{
    key_dispatch_event_t dispatch;

    (void)arg;

    for (;;)
    {
        if (xQueueReceive(s_dispatch_queue, &dispatch, portMAX_DELAY) == pdTRUE)
        {
            if ((dispatch.key_id < KEY_ID_COUNT) &&
                (dispatch.event != 0u))
            {
                key_dispatch_event(&dispatch);
            }
        }
    }
}

static void key_update_queue_high_watermarks(void)
{
    UBaseType_t waiting;

    waiting = uxQueueMessagesWaiting(s_key_queue);
    if ((uint32_t)waiting > s_stats.raw_queue_high_watermark)
    {
        s_stats.raw_queue_high_watermark = (uint32_t)waiting;
    }

    waiting = uxQueueMessagesWaiting(s_dispatch_queue);
    if ((uint32_t)waiting > s_stats.dispatch_queue_high_watermark)
    {
        s_stats.dispatch_queue_high_watermark = (uint32_t)waiting;
    }
}

static void key_report_queue_drops(void)
{
    uint32_t raw_drops;
    uint32_t dispatch_drops;

    taskENTER_CRITICAL();
    raw_drops = s_stats.raw_event_drop_count - s_raw_drop_reported;
    dispatch_drops = s_stats.dispatch_event_drop_count - s_dispatch_drop_reported;
    s_raw_drop_reported = s_stats.raw_event_drop_count;
    s_dispatch_drop_reported = s_stats.dispatch_event_drop_count;
    taskEXIT_CRITICAL();

    if (raw_drops != 0u)
    {
        io_printf("Key: raw event queue dropped=%lu; hardware reconcile active\r\n",
                  (unsigned long)raw_drops);
    }
    if (dispatch_drops != 0u)
    {
        io_printf("Key: dispatch event dropped=%lu (queue full or handlers changed)\r\n",
                  (unsigned long)dispatch_drops);
    }
}

/* ── key_task ────────────────────────────────────────────────────────── */

static void key_task_handle_release(uint32_t key_id, TickType_t release_tick)
{
    key_task_state_t *st = &s_task_state[key_id];
    uint32_t          hold_ms;

    if (!st->pressed)
    {
        return;
    }

    hold_ms = (uint32_t)((release_tick - st->press_tick) * portTICK_PERIOD_MS);
    io_printf("Key[%s]: release, held=%lums\r\n",
              key_id_name(key_id), (unsigned long)hold_ms);

    if (st->long_reported)
    {
        if (!st->long_press_ignored)
        {
            key_post_dispatch_event(key_id, KEY_EVENT_LONG_RELEASE);
        }
    }
    else
    {
        key_post_dispatch_event(key_id, KEY_EVENT_SHORT);
    }

    st->pressed       = false;
    st->long_reported = false;
    st->long_press_guarded = false;
    st->long_press_ignored = false;
}

static void key_task_check_long(uint32_t key_id)
{
    key_task_state_t *st = &s_task_state[key_id];
    TickType_t        long_ticks;
    TickType_t        elapsed;

    if (!st->pressed || st->long_reported || st->suppress_until_release)
    {
        return;
    }

    long_ticks = key_ms_to_ticks(st->long_press_ms);
    elapsed   = xTaskGetTickCount() - st->press_tick;
    if (elapsed >= long_ticks)
    {
        st->long_reported = true;
        if (st->long_press_guarded)
        {
            st->long_press_ignored = true;
            io_printf("Key[%s]: long press ignored (press began during boot guard)\r\n",
                      key_id_name(key_id));
            return;
        }
        io_printf("Key[%s]: long press, held=%lums\r\n",
                  key_id_name(key_id),
                  (unsigned long)(elapsed * portTICK_PERIOD_MS));
        key_post_dispatch_event(key_id, KEY_EVENT_LONG);
    }
}

static void key_task_apply_stable_level(uint32_t key_id,
                                        bool active,
                                        TickType_t event_tick)
{
    key_task_state_t *st = &s_task_state[key_id];

    if (active == st->pressed)
    {
        return;
    }

    if (active)
    {
        st->press_tick    = event_tick;
        st->pressed       = true;
        st->long_reported = false;
        st->long_press_ignored = false;
        st->long_press_guarded =
            (st->long_press_guard_until != 0u) &&
            ((int32_t)(event_tick - st->long_press_guard_until) < 0);
        if (st->suppress_until_release)
        {
            io_printf("Key[%s]: press suppressed until release\r\n",
                      key_id_name(key_id));
        }
        else
        {
            io_printf("Key[%s]: press\r\n", key_id_name(key_id));
        }
    }
    else
    {
        if (st->suppress_until_release)
        {
            io_printf("Key[%s]: suppressed press released\r\n",
                      key_id_name(key_id));
            st->pressed = false;
            st->long_reported = false;
            st->suppress_until_release = false;
            st->long_press_guarded = false;
            st->long_press_ignored = false;
        }
        else
        {
            key_task_handle_release(key_id, event_tick);
        }
    }
}

#ifndef KEY_USE_POLLING
static void key_task_reconcile_hw(void)
{
    uint32_t k;

    for (k = 0u; k < KEY_ID_COUNT; k++)
    {
        key_task_state_t *st = &s_task_state[k];
        uint32_t           level;
        bool               active;
        TickType_t         now;
        TickType_t         transition_tick;

        if (!key_hw_valid(k))
        {
            continue;
        }

        s_stats.reconcile_sample_count++;

        taskENTER_CRITICAL();
        level = GpioPs_ReadPin(s_key_hw[k].gpio_num);
        active = (level == s_key_hw[k].active_level);
        now = xTaskGetTickCount();
        transition_tick = now;

        if (active == st->pressed)
        {
            if (st->debounce_pending)
            {
                s_stats.debounce_cancel_count++;
            }
            st->debounce_pending = false;
            st->debounce_since_tick = 0u;
        }
        else if (!st->debounce_pending ||
                 (st->debounce_level != active))
        {
            st->debounce_pending = true;
            st->debounce_level = active;
            st->debounce_since_tick = now;
        }
        else if ((now - st->debounce_since_tick) >=
                 key_ms_to_ticks(KEY_SW_DEBOUNCE_MS))
        {
            st->debounce_pending = false;
            transition_tick = st->debounce_since_tick;
            st->debounce_since_tick = 0u;
        }
        taskEXIT_CRITICAL();

        if (!st->debounce_pending && (active != st->pressed))
        {
            s_stats.stable_commit_count++;
            key_task_apply_stable_level(k, active, transition_tick);
        }
    }
}
#endif /* !KEY_USE_POLLING */

static void key_task(void *arg)
{
    key_raw_event_t evt;
    TickType_t      poll_ticks = key_ms_to_ticks(KEY_POLL_INTERVAL_MS);

    (void)arg;

    for (;;)
    {
        if (xQueueReceive(s_key_queue, &evt, poll_ticks) == pdTRUE)
        {
            if (evt.key_id >= KEY_ID_COUNT)
            {
                continue;
            }

            {
                key_task_state_t *st = &s_task_state[evt.key_id];
                bool candidate = (evt.type == KEY_RAW_PRESS);

                if (candidate == st->pressed)
                {
                    st->debounce_pending = false;
                    st->debounce_since_tick = 0u;
                }
                else
                {
                    st->debounce_pending = true;
                    st->debounce_level = candidate;
                    st->debounce_since_tick = evt.tick;
                }
            }
        }

        key_update_queue_high_watermarks();
        key_report_queue_drops();

        /* Recover from a missed release edge (debounce / lost interrupt)
         * before the long-press check below can fire on a stale state.
         * In polling mode the poll block below already handles transitions
         * (with debounce), so reconcile is skipped to avoid bypassing it. */
#ifndef KEY_USE_POLLING
        key_task_reconcile_hw();
#endif

#ifdef KEY_USE_POLLING
        /*
         * Polling mode: detect key transitions by sampling every pin
         * level every KEY_POLL_INTERVAL_MS (the queue receive timeout).
         * active_level is per-key so both active-low and active-high keys
         * are handled by the same comparison.
         *
         * Software debounce: a transition is only accepted after the pin
         * has been stable in the new state for KEY_SW_DEBOUNCE_MS.  This
         * filters out contact bounce and glitches without the ISR's edge
         * debounce window.  With KEY_POLL_INTERVAL_MS=10 and
         * KEY_SW_DEBOUNCE_MS=50, worst-case detection latency is ~60 ms.
         */
        {
            uint32_t  k;
            TickType_t now = xTaskGetTickCount();
            for (k = 0u; k < KEY_ID_COUNT; k++)
            {
                key_task_state_t *st     = &s_task_state[k];
                uint32_t           level;
                uint32_t           active;
                bool               pressed_now;

                if (!key_hw_valid(k))
                {
                    continue;
                }

                level       = GpioPs_ReadPin(s_key_hw[k].gpio_num);
                active      = s_key_hw[k].active_level;
                pressed_now = (level == active);

                if (pressed_now == st->pressed)
                {
                    /* Pin matches stable state — reset debounce tracking. */
                    if (st->debounce_tick != 0u)
                    {
                        s_stats.debounce_cancel_count++;
                    }
                    st->debounce_tick = 0u;
                    continue;
                }

                /* Pin differs from stable state — potential transition. */
                if (st->debounce_tick == 0u)
                {
                    st->debounce_tick = now;
                }
                else if ((now - st->debounce_tick) >=
                         key_ms_to_ticks(KEY_SW_DEBOUNCE_MS))
                {
                    TickType_t transition_tick = st->debounce_tick;

                    /* Pin has been stable in the new state for the debounce
                     * window — accept the transition. */
                    s_stats.stable_commit_count++;
                    key_task_apply_stable_level(k, pressed_now, transition_tick);
                    st->debounce_tick = 0u;
                }
            }
        }
#endif /* KEY_USE_POLLING */

        /* Long-press detection for every fitted key. */
        {
            uint32_t k;
            for (k = 0u; k < KEY_ID_COUNT; k++)
            {
                if (key_hw_valid(k))
                {
                    key_task_check_long(k);
                }
            }
        }
    }
}

/* ── Public API ──────────────────────────────────────────────────────── */

static void key_register_pin(uint32_t key_id)
{
    const key_hw_t *hw = &s_key_hw[key_id];

    gpio_mode_set(hw->io_num, GPIO_MODE_INPUT, hw->pull, GPIO_LOW_SLEW_RATE);
    gpio_af_set(hw->io_num, GPIO_AF_7);

    GpioPs_SetDirectionPin(hw->gpio_num, GPIOPS_INPUT_PIN);
    GpioPs_IntrDisablePin(hw->gpio_num);
    GpioPs_DebouncePin(hw->gpio_num);

    GpioPs_PinIntrClear(hw->gpio_num);

    /* Carry the key_id through private_data so the ISR doesn't have to
     * do a gpio_num → key_id lookup. */
    GpioPs_RegisterIrq(hw->gpio_num, key_irq_handler, (void *)(uintptr_t)key_id);

#ifndef KEY_USE_POLLING
    GpioPs_IntrEnablePin(hw->gpio_num, GPIOPS_INTR_GPIO_CLK_EDGE);
    /* GIC handler is shared across all GPIO pins; register it once. */
    if (!s_gic_registered)
    {
        bsp_gic_register_handler(U560_GPIO_CONTROLLER_IRQn, GpioPs_IntrHandler);
        bsp_gic_enable(U560_GPIO_CONTROLLER_IRQn);
        s_gic_registered = true;
    }
#endif
}

int key_init(void)
{
    uint32_t k;

    if (s_initialized != 0u)
    {
        return 0;
    }

    /* Per-key defaults — runtime callers can override per key. */
    s_task_state[KEY_ID_POWER].long_press_ms         = KEY_LONG_PRESS_MS;
    s_task_state[KEY_ID_FACTORY_RESET].long_press_ms = KEY_FACTORY_LONG_PRESS_MS;
    s_task_state[KEY_ID_WPS].long_press_ms           = KEY_LONG_PRESS_MS;

    s_key_queue = xQueueCreate(KEY_QUEUE_LENGTH, sizeof(key_raw_event_t));
    if (s_key_queue == (QueueHandle_t)0)
    {
        return -1;
    }
    s_dispatch_queue = xQueueCreate(KEY_DISPATCH_QUEUE_LENGTH,
                                    sizeof(key_dispatch_event_t));
    if (s_dispatch_queue == (QueueHandle_t)0)
    {
        vQueueDelete(s_key_queue);
        s_key_queue = (QueueHandle_t)0;
        return -2;
    }
    s_stats = (key_stats_t){ 0 };
    s_binding_generation = 0u;
    s_raw_drop_reported = 0u;
    s_dispatch_drop_reported = 0u;

    if (xTaskCreate(key_dispatch_task, "keyevt",
                    KEY_DISPATCH_TASK_STACK_DEPTH, (void *)0,
                    KEY_DISPATCH_TASK_PRIORITY,
                    &s_dispatch_task_handle) != pdPASS)
    {
        vQueueDelete(s_dispatch_queue);
        vQueueDelete(s_key_queue);
        s_dispatch_queue = (QueueHandle_t)0;
        s_key_queue = (QueueHandle_t)0;
        return -3;
    }

    if (xTaskCreate(key_task, "keytsk", KEY_TASK_STACK_DEPTH,
                    (void *)0, KEY_TASK_PRIORITY,
                    &s_key_task_handle) != pdPASS)
    {
        vTaskDelete(s_dispatch_task_handle);
        s_dispatch_task_handle = (TaskHandle_t)0;
        vQueueDelete(s_dispatch_queue);
        vQueueDelete(s_key_queue);
        s_dispatch_queue = (QueueHandle_t)0;
        s_key_queue = (QueueHandle_t)0;
        return -4;
    }

    for (k = 0u; k < KEY_ID_COUNT; k++)
    {
        uint32_t level;

        if (!key_hw_valid(k))
        {
            continue; /* slot not fitted on this board */
        }

        key_register_pin(k);

        level = GpioPs_ReadPin(s_key_hw[k].gpio_num);
        s_isr[k].raw_active =
            (level == s_key_hw[k].active_level) ? 1u : 0u;
        s_task_state[k].debounce_pending = false;
        s_task_state[k].debounce_since_tick = 0u;
        s_task_state[k].long_press_guard_until = 0u;
        if (level == s_key_hw[k].active_level)
        {
            key_raw_event_t evt = { k, KEY_RAW_PRESS, xTaskGetTickCount() };
            (void)xQueueSendToBack(s_key_queue, &evt, 0u);
        }
    }

    s_initialized = 1u;

#ifdef KEY_USE_POLLING
    io_printf("Key: %u keys registered, polling mode\r\n", (unsigned)KEY_ID_COUNT);
#else
    io_printf("Key: %u keys registered, interrupt mode\r\n", (unsigned)KEY_ID_COUNT);
#endif

    return 0;
}

void key_set_long_press_ms(uint32_t key_id, uint32_t ms)
{
    if ((ms == 0u) || (key_id >= KEY_ID_COUNT))
    {
        return;
    }
    s_task_state[key_id].long_press_ms = ms;
}

void key_deinit(uint32_t key_id)
{
    if (!key_hw_valid(key_id))
    {
        return;
    }

    GpioPs_IntrDisablePin(s_key_hw[key_id].gpio_num);
    GpioPs_PinIntrClear(s_key_hw[key_id].gpio_num);

    io_printf("Key[%s]: deinit\r\n", key_id_name(key_id));
}

void key_deinit_all(void)
{
    uint32_t k;

    for (k = 0u; k < KEY_ID_COUNT; k++)
    {
        key_deinit(k);
    }

    /* Disable the shared GIC IRQ line and clear its pending status so the
     * next boot starts clean.  Only do this when tearing down all keys,
     * not for a single-key deinit (the other keys still need interrupts). */
    bsp_gic_disable(KEY_GIC_IRQ);
    io_out32(KEY_GICD_ICPENDR_ADDR, KEY_GIC_IRQ_BIT);
    s_gic_registered = false;

    io_printf("Key: deinit all (GIC disabled)\r\n");
}

int key_register_event_handler(uint32_t key_id, uint32_t event,
                               key_event_handler_t handler, void *ctx)
{
    uint32_t i;

    if ((handler == (key_event_handler_t)0) || (key_id >= KEY_ID_COUNT))
    {
        return -1;
    }

    taskENTER_CRITICAL();

    for (i = 0u; i < s_binding_count; i++)
    {
        if ((s_bindings[i].key_id == key_id) &&
            (s_bindings[i].event == event) &&
            (s_bindings[i].handler == handler))
        {
            taskEXIT_CRITICAL();
            return 0;
        }
    }

    if (s_binding_count >= KEY_MAX_BINDINGS)
    {
        taskEXIT_CRITICAL();
        return -2;
    }

    s_bindings[s_binding_count].key_id  = key_id;
    s_bindings[s_binding_count].event   = event;
    s_bindings[s_binding_count].handler = handler;
    s_bindings[s_binding_count].ctx     = ctx;
    s_binding_count++;
    s_binding_generation++;

    taskEXIT_CRITICAL();
    return 0;
}

int key_unregister_event_handler(uint32_t key_id, uint32_t event,
                                 key_event_handler_t handler)
{
    uint32_t i;

    if ((handler == (key_event_handler_t)0) || (key_id >= KEY_ID_COUNT))
    {
        return -1;
    }

    taskENTER_CRITICAL();

    for (i = 0u; i < s_binding_count; i++)
    {
        if ((s_bindings[i].key_id == key_id) &&
            (s_bindings[i].event == event) &&
            (s_bindings[i].handler == handler))
        {
            for (; i < s_binding_count - 1u; i++)
            {
                s_bindings[i] = s_bindings[i + 1u];
            }
            s_binding_count--;
            s_binding_generation++;
            taskEXIT_CRITICAL();
            return 0;
        }
    }

    taskEXIT_CRITICAL();
    return -3;
}

uint32_t key_is_pressed(uint32_t key_id)
{
    if (key_id >= KEY_ID_COUNT)
    {
        return 0u;
    }
    return (s_task_state[key_id].pressed) ? 1u : 0u;
}

int key_suppress_current_press(uint32_t key_id)
{
    key_task_state_t *st;
    int suppressed = 0;

    if (!key_hw_valid(key_id))
    {
        return -1;
    }

    st = &s_task_state[key_id];
    taskENTER_CRITICAL();
    if (GpioPs_ReadPin(s_key_hw[key_id].gpio_num) ==
        s_key_hw[key_id].active_level)
    {
        st->suppress_until_release = true;
        st->pressed = true;
        st->press_tick = xTaskGetTickCount();
        st->long_reported = false;
        st->debounce_pending = false;
        st->debounce_since_tick = 0u;
        suppressed = 1;
    }
    taskEXIT_CRITICAL();

    if (suppressed != 0)
    {
        io_printf("Key[%s]: current press suppressed until release\r\n",
                  key_id_name(key_id));
    }

    return suppressed;
}

void key_set_long_press_guard_ms(uint32_t key_id, uint32_t guard_ms)
{
    if (key_id >= KEY_ID_COUNT)
    {
        return;
    }

    taskENTER_CRITICAL();
    s_task_state[key_id].long_press_guard_until =
        xTaskGetTickCount() + key_ms_to_ticks(guard_ms);
    taskEXIT_CRITICAL();
}

int key_get_stats(key_stats_t *stats)
{
    if (stats == (key_stats_t *)0)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    *stats = s_stats;
    taskEXIT_CRITICAL();
    return 0;
}
