#include "runtime_power.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "basic_io.h"
#include "key.h"
#include "nand_lfs_port.h"
#include "poweroff_charge_internal.h"
#include "soc_reset.h"
#include "sys_monitor.h"
#include "system_time_service.h"

/* In runtime mode a 2-second long-press threshold starts the shutdown
 * sequence.  Power-off charging mode keeps the driver default (1500 ms). */
#define RUNTIME_KEY_LONG_PRESS_MS     2000u

#define RUNTIME_BOOT_GUARD_MS         10000u
#define FACTORY_RESET_FLAG_PATH       "/.factory_reset"

#define RUNTIME_BATTERY_POLL_CHARGING_MS    10000u
#define RUNTIME_BATTERY_POLL_IDLE_MS        30000u

#define RUNTIME_LOWBATT_CONFIRM_MS         10000u
#define RUNTIME_LOWBATT_POLL_MS            1000u
#define RUNTIME_LOWBATT_MAX_SAMPLE_GAP_MS  2500u
#define RUNTIME_LOWBATT_MAX_WAIT_MS        30000u

/* Shutdown sequence timing:
 *   t=0     (key held 2 s)  → LONG event: enter SHUTDOWN_INTENT, WiFi LED
 *                              fast-blink, send CFUN=0 to CP
 *   t=2 s   (key held 4 s)  → turn off all LEDs.  If the key is still
 *                              held, wait for release; if already released,
 *                              power off immediately.
 * The independent timer (s_shutdown_start_tick) is captured once at
 * LONG and never reset, so any brief release-and-repress inside the
 * 2–4 s window is ignored — the user is treated as having held the
 * key continuously. */
#define SHUTDOWN_WINDOW_MS            2000u
#define SHUTDOWN_POLL_INTERVAL_MS     100u
#define SHUTDOWN_CFUN_WAIT_MS         2000u

/* EVB 默认表 (4.2V 体系) */
static const battery_mv_percent_point_t s_mv_percent_table_default[] =
{
    { 4100u, 100u },
    { 3900u,  80u },
    { 3700u,  60u },
    { 3500u,  40u },
    { 3300u,  20u },
};

__attribute__((weak)) const battery_mv_percent_point_t *
runtime_power_board_percent_table(size_t *count)
{
    if (count != (size_t *)0)
    {
        *count = sizeof(s_mv_percent_table_default) /
                 sizeof(s_mv_percent_table_default[0u]);
    }
    return s_mv_percent_table_default;
}

static uint8_t runtime_power_mv_to_percent(uint32_t mv)
{
    size_t i;
    size_t n = 0u;
    const battery_mv_percent_point_t *table = runtime_power_board_percent_table(&n);

    /* 阶梯查表: 电压达到某档位才显示该档百分比 (保守取下界) */
    for (i = 0u; i < n; i++)
    {
        if (mv >= table[i].mv)
        {
            return table[i].percent;
        }
    }

    return 0u;
}

/* 百分比滞后去抖: 记录上次百分比, 仅当电压变化足以跨越档位中点时才切换,
 * 避免在临界电压(如4000mV)附近因采样波动导致百分比反复跳变。
 * 滞后量取相邻档位间隔的一半(约100mV)。 */
#define PERCENT_HYSTERESIS_MV  100u

#define PERCENT_DESCENT_CONFIRM_MS  30000u

static uint8_t s_last_percent = 0xffu;  /* 0xff=无效, 首次直接查表 */
static bool        s_descent_pending;
static TickType_t  s_descent_pending_tick;

static uint8_t runtime_power_mv_to_percent_hyst(uint32_t mv, bool charging)
{
    uint8_t raw_percent = runtime_power_mv_to_percent(mv);

    /* 首次或电池无效, 直接返回 */
    if (s_last_percent == 0xffu)
    {
        s_descent_pending = false;
        /* 充电中不允许初始化为100%, 降为80% */
        if (charging && (raw_percent == 100u))
        {
            s_last_percent = 80u;
            return 80u;
        }
        s_last_percent = raw_percent;
        return raw_percent;
    }

    /* 充电中且上次显示100%(从充满切换到充电): 立即降档,
     * 100%只能由charge_stopped=true强制设置, 充电中不允许保持100% */
    if (charging && (s_last_percent == 100u))
    {
        uint8_t capped = (raw_percent >= 100u) ? 80u : raw_percent;
        s_last_percent = capped;
        s_descent_pending = false;
        return capped;
    }

    /* 与上次相同, 无需变化 */
    if (raw_percent == s_last_percent)
    {
        s_descent_pending = false;
        return s_last_percent;
    }

    if (raw_percent > s_last_percent)
    {
        s_descent_pending = false;

        if (!charging)
        {
            return s_last_percent;
        }

        /* 充电中(未充满)不允许上升到100%, 保持当前档位,
         * 100% 只能由 charge_stopped=true 强制设置 */
        if (raw_percent == 100u)
        {
            return s_last_percent;
        }

        /* 其他档位上升: 需比上升前档位门槛高出 HYSTERESIS 才确认 */
        size_t i;
        size_t n = 0u;
        const battery_mv_percent_point_t *table = runtime_power_board_percent_table(&n);
        for (i = 0u; i < n; i++)
        {
            if (table[i].percent == s_last_percent)
            {
                uint32_t threshold = table[i].mv + PERCENT_HYSTERESIS_MV;
                if (mv >= threshold)
                {
                    s_last_percent = raw_percent;
                    return raw_percent;
                }
                break;
            }
        }
        /* 未达滞后阈值, 保持上次 */
        return s_last_percent;
    }
    else
    {
        /* 电压下降: 需比当前档位(s_last_percent)门槛低出 HYSTERESIS 才确认下降,
         * 查找当前档位门槛而非目标档位, 避免跳级时门槛过低导致卡在高档 */
        size_t i;
        size_t n = 0u;
        const battery_mv_percent_point_t *table = runtime_power_board_percent_table(&n);
        for (i = 0u; i < n; i++)
        {
            if (table[i].percent == s_last_percent)
            {
                uint32_t threshold = (table[i].mv > PERCENT_HYSTERESIS_MV)
                                     ? (table[i].mv - PERCENT_HYSTERESIS_MV)
                                     : 0u;
                if (mv < threshold)
                {
                    if (!s_descent_pending)
                    {
                        s_descent_pending = true;
                        s_descent_pending_tick = xTaskGetTickCount();
                        return s_last_percent;
                    }
                    if ((xTaskGetTickCount() - s_descent_pending_tick) <
                        pdMS_TO_TICKS(PERCENT_DESCENT_CONFIRM_MS))
                    {
                        return s_last_percent;
                    }
                    s_descent_pending = false;
                    s_last_percent = raw_percent;
                    return raw_percent;
                }
                break;
            }
        }
        /* 未达滞后阈值, 保持上次 */
        s_descent_pending = false;
        return s_last_percent;
    }
}

uint8_t runtime_power_percent_from_mv(uint32_t mv, bool charging)
{
    return runtime_power_mv_to_percent_hyst(mv, charging);
}

typedef enum
{
    SHUTDOWN_STATE_IDLE,
    SHUTDOWN_STATE_INTENT,        /* 2 s reached, waiting for 4 s */
    SHUTDOWN_STATE_WAIT_RELEASE,  /* 4 s reached, key still held */
} shutdown_state_t;

static pwr_common_state_t s_runtime_power;
static TaskHandle_t s_runtime_power_task;
static volatile shutdown_state_t s_shutdown_state;
static volatile bool s_shutdown_request_pending;
static TickType_t s_shutdown_request_tick;
static TickType_t s_shutdown_start_tick;   /* 独立计时变量 */
static bool s_shutdown_cfun_sent;
static TickType_t s_boot_guard_tick;       /* 开机保护窗起算点 */

static runtime_power_cb_t s_user_cb;
static void              *s_user_cb_data;

static runtime_power_status_t s_runtime_power_status;

/* --------------------------------------------------------------------------
 * Power-key event handlers for runtime phase
 *
 * Registered with the generic key driver (key.c) which runs its own
 * key_task and the deferred event task.  The ISR → queue → task pipeline is
 * completely transparent to these handlers — they are plain deferred
 * callbacks.
 *
 * Event dispatch (power key):
 *   KEY_EVENT_SHORT        → persist runtime state, print battery info + wake WiFi
 *                            (ignored while a shutdown sequence is running)
 *   KEY_EVENT_LONG         → 2 s held: enter SHUTDOWN_INTENT, start WiFi LED
 *                            fast-blink, request main loop to send CFUN=0
 *   KEY_EVENT_LONG_RELEASE → ignored — shutdown completion is driven by the
 *                            main loop polling key_is_pressed() against the
 *                            independent timer, so release-and-repress inside
 *                            the 2–4 s window is treated as continuous hold
 * -------------------------------------------------------------------------- */
static void runtime_key_short_handler_power(void *ctx)
{
    (void)ctx;

    /* Ignore short presses while the shutdown sequence is active — covers
     * the release-and-repress case inside the 2–4 s window. */
    if (s_shutdown_state != SHUTDOWN_STATE_IDLE
    )
    {
        return;
    }

    if (s_runtime_power.battery_valid)
    {
        uint8_t percent = runtime_power_mv_to_percent_hyst(s_runtime_power.battery_mv,
                                                            s_runtime_power.charging);
        if (s_runtime_power.charge_stopped)
        {
            percent = 100u;
        }
        io_printf("Runtime key: short press, battery_percent=%u%% battery_mv=%lu battery_adc=%lu ntc_adc=0x%lx charger_online=%d charging=%d charge_full=%d\r\n",
                  (unsigned int)percent,
                  (unsigned long)s_runtime_power.battery_mv,
                  (unsigned long)s_runtime_power.battery_adc,
                  (unsigned long)s_runtime_power.ntc_adc,
                  (int)s_runtime_power.charger_online,
                  (int)s_runtime_power.charging,
                  (int)s_runtime_power.charge_stopped);
    }
    else
    {
        io_printf("Runtime key: short press, battery info not available\r\n");
    }

}

static void runtime_key_short_handler_action(void *ctx)
{
    (void)ctx;

    if (s_shutdown_state != SHUTDOWN_STATE_IDLE
    )
    {
        return;
    }


    io_printf("Runtime key: wake up WiFi\r\n");
}

static bool runtime_power_shutdown_allowed(void)
{
    if (s_shutdown_state != SHUTDOWN_STATE_IDLE
    )
    {
        return false;
    }

    if ((xTaskGetTickCount() - s_boot_guard_tick) <
        pwr_common_ms_to_ticks(RUNTIME_BOOT_GUARD_MS))
    {
        io_printf("Runtime key: long press ignored (boot guard)\r\n");
        return false;
    }

    return true;
}

static void runtime_power_begin_shutdown(TickType_t xStartTick)
{
    s_shutdown_state = SHUTDOWN_STATE_INTENT;
    s_shutdown_start_tick = xStartTick;
    s_shutdown_cfun_sent = false;

    io_printf("Runtime key: long press 2 s, shutdown intent, WiFi LED fast-blink\r\n");

    /* Visual feedback during the 2–4 s hold window (product-specific). */
}

#if !defined(ENABLE_U560_LVGL) || (ENABLE_U560_LVGL != 1)
static void runtime_power_start_shutdown(void)
{
    if (!runtime_power_shutdown_allowed())
    {
        return;
    }

    runtime_power_begin_shutdown(xTaskGetTickCount());
}
#endif

void runtime_power_request_shutdown(void)
{
    TickType_t xRequestTick;

    if (!runtime_power_shutdown_allowed())
    {
        return;
    }

    xRequestTick = xTaskGetTickCount();
    taskENTER_CRITICAL();
    if ((s_shutdown_state == SHUTDOWN_STATE_IDLE) && !s_shutdown_request_pending)
    {
        s_shutdown_request_tick = xRequestTick;
        s_shutdown_request_pending = true;
    }
    taskEXIT_CRITICAL();

}

static void runtime_key_long_handler(void *ctx)
{
    (void)ctx;

    runtime_power_start_shutdown();
}

/* --------------------------------------------------------------------------
 * Factory-reset key event handlers
 *
 * Short press currently has no action — just print.
 *
 * Long press is split in two stages:
 *   KEY_EVENT_LONG         (2 s held)  → write the /.factory_reset flag and
 *                                        arm the reset (no reboot yet)
 *   KEY_EVENT_LONG_RELEASE (release)   → send the normal reset (RESET_NORMAL)
 *                                        only if the flag was written OK
 * -------------------------------------------------------------------------- */
static bool s_factory_reset_armed;

void factory_key_short_handler(void *ctx)
{
    (void)ctx;

    io_printf("Factory key: short press (no action)\r\n");
}

int factory_reset_mark_pending(void)
{
    lfs_file_t flag_file;
    int err;

    if (!g_lfs_data_mounted)
    {
        io_printf("Factory reset: data partition unavailable\r\n");
        return -1;
    }

    err = lfs_file_open(&g_lfs_data, &flag_file, FACTORY_RESET_FLAG_PATH,
                        LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC);
    if (err != LFS_ERR_OK)
    {
        io_printf("Factory reset: flag create failed (%d)\r\n", err);
        return -1;
    }

    err = lfs_file_close(&g_lfs_data, &flag_file);
    if (err != LFS_ERR_OK)
    {
        io_printf("Factory reset: flag close failed (%d)\r\n", err);
        return -1;
    }

    return 0;
}

void factory_reset_reboot(void)
{
    key_deinit_all();
    if (cp_rwnv_data_erase() != 0)
    {
        io_printf("Factory reset: CP RWNV erase failed\r\n");
    }
    sys_monitor_silent_reboot();
}

void factory_key_long_handler(void *ctx)
{
    (void)ctx;

    /* Stage 1 (key held 2 s): persist the factory-reset flag only.
     * The actual reset is deferred until the key is released. */
    if (factory_reset_mark_pending() != 0)
    {
        s_factory_reset_armed = false;
        return;
    }

    s_factory_reset_armed = true;
    io_printf("Factory key: long press, factory reset armed (reset on release)\r\n");
}

void factory_key_long_release_handler(void *ctx)
{
    (void)ctx;

    /* Stage 2 (key released after a 2 s hold): send the normal reset. */
    if (!s_factory_reset_armed)
    {
        io_printf("Factory key: release, flag not written — no reset\r\n");
        return;
    }

    s_factory_reset_armed = false;
    io_printf("Factory key: release, factory reset\r\n");
    factory_reset_reboot();
}

static uint8_t    s_lowbatt_pending;
static TickType_t s_lowbatt_start_tick;
static TickType_t s_lowbatt_confirm_tick;
static TickType_t s_lowbatt_last_sample_tick;
static uint32_t   s_lowbatt_sample_cnt;

static void runtime_power_execute_shutdown(pwr_common_state_t *state);


static void runtime_power_lowbatt_check(pwr_common_state_t *state)
{
    bool new_sample = false;

    if (!pwr_common_board_lowbatt_shutdown_enabled(state))
    {
        return;
    }

    if (s_shutdown_state != SHUTDOWN_STATE_IDLE)
    {
        s_lowbatt_pending = 0u;
        return;
    }

    if (!state->battery_valid || state->charger_online ||
        (state->battery_mv >= pwr_common_board_lowbatt_shutdown_mv()))
    {
        s_lowbatt_pending = 0u;
        return;
    }

    if (s_lowbatt_pending == 0u)
    {
        s_lowbatt_pending = 1u;
        s_lowbatt_start_tick = xTaskGetTickCount();
        s_lowbatt_confirm_tick = s_lowbatt_start_tick;
        s_lowbatt_last_sample_tick = s_lowbatt_confirm_tick;
        s_lowbatt_sample_cnt = state->battery_sample_cnt;
        io_printf("Runtime power: battery %lumV below low-batt threshold %lumV, confirming for 10 s\r\n",
                  (unsigned long)state->battery_mv,
                  (unsigned long)pwr_common_board_lowbatt_shutdown_mv());
        (void)pwr_common_request_battery(state);
        return;
    }

    if (state->battery_sample_cnt != s_lowbatt_sample_cnt)
    {
        TickType_t xNow = xTaskGetTickCount();

        if (pwr_common_elapsed_ms(s_lowbatt_last_sample_tick) >
            RUNTIME_LOWBATT_MAX_SAMPLE_GAP_MS)
        {
            s_lowbatt_confirm_tick = xNow;
        }

        s_lowbatt_sample_cnt = state->battery_sample_cnt;
        s_lowbatt_last_sample_tick = xNow;
        new_sample = true;
    }

    if (new_sample &&
        (pwr_common_elapsed_ms(s_lowbatt_confirm_tick) >= RUNTIME_LOWBATT_CONFIRM_MS))
    {
        io_printf("Runtime power: low battery confirmed (%lumV), shutting down\r\n",
                  (unsigned long)state->battery_mv);
        s_lowbatt_pending = 0u;
        runtime_power_execute_shutdown(state);
        return;
    }

    if (pwr_common_elapsed_ms(s_lowbatt_start_tick) >= RUNTIME_LOWBATT_MAX_WAIT_MS)
    {
        io_printf("Runtime power: low battery sampling timeout (%lumV), shutting down\r\n",
                  (unsigned long)state->battery_mv);
        s_lowbatt_pending = 0u;
        runtime_power_execute_shutdown(state);
    }
}

static void runtime_key_long_release_handler(void *ctx)
{
    (void)ctx;

    /* Shutdown completion is driven entirely by the main loop polling
     * key_is_pressed() against the independent timer.  This callback is
     * intentionally a no-op so that a release inside the 2–4 s window
     * (or after 4 s) does not race with the main loop's state machine.
     * The release-and-repress case is also handled here: by ignoring the
     * release event, the timer keeps running and the repress is treated
     * as continuous hold. */
}

int runtime_power_register_cb(runtime_power_cb_t cb, void *user_data)
{
    taskENTER_CRITICAL();
    s_user_cb      = cb;
    s_user_cb_data = user_data;
    taskEXIT_CRITICAL();
    return 0;
}

int runtime_power_unregister_cb(void)
{
    taskENTER_CRITICAL();
    s_user_cb      = (runtime_power_cb_t)0;
    s_user_cb_data = (void *)0;
    taskEXIT_CRITICAL();
    return 0;
}

int runtime_power_get_status(runtime_power_status_t *st)
{
    if (st == (runtime_power_status_t *)0)
    {
        return -1;
    }

    if (s_runtime_power_task == (TaskHandle_t)0)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    *st = s_runtime_power_status;
    taskEXIT_CRITICAL();

    return 0;
}

static void runtime_power_notify(runtime_power_event_t evt,
                                 const pwr_common_state_t *state)
{
    runtime_power_cb_t      cb;
    void                   *data;
    runtime_power_status_t  st;

    st.battery_status_valid = (state->battery_sample_cnt != 0u);
    st.battery_present = state->battery_valid;
    st.battery_mv     = state->battery_valid ? state->battery_mv : 0u;
    st.battery_adc    = state->battery_valid ? state->battery_adc : 0u;
    st.ntc_adc        = state->ntc_adc;
    st.battery_sample_cnt = state->battery_sample_cnt;
    st.charger_online = state->charger_online;
    st.charging       = state->charging && state->battery_valid;
    st.charge_full    = state->charge_stopped;
    st.battery_percent = state->battery_valid
                         ? runtime_power_mv_to_percent_hyst(state->battery_mv,
                                                            state->charging)
                         : 0u;
    /* 充满(charge_stopped)强制 100%, 即使电压未到门槛 */
    if (state->charge_stopped)
    {
        st.battery_percent = 100u;
    }
    else if (!state->battery_valid)
    {
        s_last_percent = 0xffu;  /* 电池无效, 重置滞后状态 */
    }

    taskENTER_CRITICAL();
    s_runtime_power_status = st;
    taskEXIT_CRITICAL();

    taskENTER_CRITICAL();
    cb   = s_user_cb;
    data = s_user_cb_data;
    taskEXIT_CRITICAL();

    if (cb == (runtime_power_cb_t)0)
    {
        return;
    }

    cb(evt, &st, data);
}

void pwr_common_on_battery_updated(const pwr_common_state_t *state)
{
    runtime_power_notify(RUNTIME_POWER_EVT_BATTERY_UPDATE, state);
}

/*
 * One-time HW check at boot: if USB was already plugged in when A7 started,
 * CM3 won't send a CHARGER_STATE message (no state change).  Sync the
 * initial state here; subsequent events come via CM3 messages.
 */
static void runtime_power_sync_charger_boot(pwr_common_state_t *state)
{
    int plugged = pwr_common_charger_is_plugged();

    if (!plugged || state->charger_online)
    {
        return;
    }

    io_printf("Runtime power: charger present at boot\r\n");
    state->charger_online = true;
    state->pending_charger_state_changed = true;
}

static void runtime_power_process_events(pwr_common_state_t *state)
{
    if (state->pending_charger_state_changed)
    {
        state->pending_charger_state_changed = false;
        state->pending_charger_removed = false;

        if (state->charger_online)
        {
            io_printf("Runtime power: Charger inserted\r\n");
            /* 仅当未充满或电压已跌破恢复阈值时才重新启动充电判定;
             * 已充满且电压仍高时保持充满状态, 避免插拔循环空充 */
            if (!state->charge_stopped ||
                (state->battery_mv < PWR_COMMON_DEFAULT_RESTART_MV))
            {
                state->charging = true;
                state->charge_stopped = false;
                state->stable_base_mv = state->battery_mv;
                state->stable_start_tick = 0u;
            }
            else
            {
                /* 已充满, 电压仍高, 保持充满状态不重新充 */
                state->charging = false;
            }
            (void)pwr_common_request_battery(state);
            (void)pwr_common_request_ntc(state);
            state->last_battery_poll_tick = xTaskGetTickCount();
            runtime_power_notify(RUNTIME_POWER_EVT_CHARGER_INSERT, state);
        }
        else
        {
            io_printf("Runtime power: Charger removed\r\n");
            state->charging = false;
            /* 不清零 charge_stopped, 保持充满状态;
             * 电压自然下降到 <恢复阈值 后由恢复逻辑清除 */
            state->stable_start_tick = 0u;
            runtime_power_notify(RUNTIME_POWER_EVT_CHARGER_REMOVE, state);
        }
    }

    /* 充满判定 (仅充电中) */
    if (state->charging && state->battery_valid)
    {
        if (!state->charge_stopped &&
            pwr_common_battery_full_or_stable(state, PWR_COMMON_DEFAULT_FULL_MV))
        {
            io_printf("Runtime power: charge full adc=%lu voltage=%lumV stable_base=%lumV stable_ms=%lu\r\n",
                      (unsigned long)state->battery_adc,
                      (unsigned long)state->battery_mv,
                      (unsigned long)state->stable_base_mv,
                      (unsigned long)((state->stable_start_tick != 0u) ? pwr_common_elapsed_ms(state->stable_start_tick) : 0u));
            io_printf("Runtime power: charger disable hook skipped, CM3 owns charger\r\n");
            state->charge_stopped = true;
            state->charging = false;
            runtime_power_notify(RUNTIME_POWER_EVT_CHARGE_FULL, state);
        }
    }

    /* 恢复充电: 仅在充电器在线且充满后电压跌破阈值时触发 */
    if (state->battery_valid && state->charge_stopped &&
        (state->battery_mv < PWR_COMMON_DEFAULT_RESTART_MV))
    {
        if (state->charger_online)
        {
            io_printf("Runtime power: battery below restart adc=%lu voltage=%lumV restart=%lumV\r\n",
                      (unsigned long)state->battery_adc,
                      (unsigned long)state->battery_mv,
                      (unsigned long)PWR_COMMON_DEFAULT_RESTART_MV);
            state->charge_stopped = false;
            state->charging = true;
            state->stable_base_mv = state->battery_mv;
            state->stable_start_tick = 0u;
            runtime_power_notify(RUNTIME_POWER_EVT_CHARGE_RESTART, state);
        }
        else
        {
            state->charge_stopped = false;
            state->charging = false;
        }
    }
}

/* Send the actual power-off / reboot-to-charge request to CM3, choosing
 * the action based on whether USB is plugged in.  Mirrors the previous
 * long-release handler's logic, now invoked from the main-loop state
 * machine. */
static void runtime_power_execute_shutdown(pwr_common_state_t *state)
{
    int charger_plugged = pwr_common_charger_is_plugged();
    uint32_t action;

    if (charger_plugged)
    {
        action = RESET_CHARGER;
        io_printf("Runtime key: shutdown, charger present, reboot to charge mode\r\n");
    }
    else
    {
        action = SYS_POWER_OFF;
        io_printf("Runtime key: shutdown, request power off\r\n");
    }


    (void)u560_system_time_flush_now();
    if (pwr_common_send_pwroff_reset(state, action) != 0)
    {
        vTaskDelay(pdMS_TO_TICKS(100U));
        if (pwr_common_send_pwroff_reset(state, action) != 0)
        {
            io_printf("Runtime power: shutdown request send failed twice, resume running\r\n");
        }
    }

    s_shutdown_state = SHUTDOWN_STATE_IDLE;
    s_shutdown_cfun_sent = false;
}

/* Step the shutdown state machine.  Called every loop iteration from
 * runtime_power_task.  Uses s_shutdown_start_tick (the independent timer
 * captured at the 2 s LONG event) so that any release-and-repress inside
 * the 2–4 s window is ignored — the timer keeps counting regardless of
 * intermediate key state changes. */
static void runtime_power_shutdown_step(pwr_common_state_t *state)
{
    bool xRequestPending;
    TickType_t xRequestTick = 0U;

    taskENTER_CRITICAL();
    xRequestPending = s_shutdown_request_pending;
    if (xRequestPending)
    {
        xRequestTick = s_shutdown_request_tick;
        s_shutdown_request_pending = false;
    }
    taskEXIT_CRITICAL();

    if (xRequestPending && (s_shutdown_state == SHUTDOWN_STATE_IDLE))
    {
        runtime_power_begin_shutdown(xRequestTick);
    }

    if (s_shutdown_state == SHUTDOWN_STATE_IDLE)
    {
        return;
    }

    if (s_shutdown_state == SHUTDOWN_STATE_INTENT)
    {
        /* Send CFUN=0 to CP once, immediately after entering INTENT.
         * The 1 s delay simulates waiting for CP to reply OK. */
        if (!s_shutdown_cfun_sent)
        {
            s_shutdown_cfun_sent = true;
            io_printf("Runtime power: send CFUN=0 to CP\r\n");
            vTaskDelay(pwr_common_ms_to_ticks(SHUTDOWN_CFUN_WAIT_MS));
            io_printf("Runtime power: CP replied OK\r\n");
        }

        /* 4 s boundary (2 s after the LONG event): turn off all LEDs. */
        if (pwr_common_elapsed_ms(s_shutdown_start_tick) >= SHUTDOWN_WINDOW_MS)
        {

            if (key_is_pressed(KEY_ID_POWER) != 0u)
            {
                /* Key still held at 4 s: wait for the user to release
                 * before sending the power-off message. */
                io_printf("Runtime key: 4 s reached, key still held, wait for release\r\n");
                s_shutdown_state = SHUTDOWN_STATE_WAIT_RELEASE;
            }
            else
            {
                /* Key already released inside 2–4 s: power off now. */
                io_printf("Runtime key: 4 s reached, key released, power off\r\n");
                runtime_power_execute_shutdown(state);
            }
        }
        return;
    }

    if (s_shutdown_state == SHUTDOWN_STATE_WAIT_RELEASE)
    {
        /* Poll the physical key state; release is detected here rather
         * than via the LONG_RELEASE callback so that a repress (which
         * would re-arm SHORT/LONG detection in the key driver) cannot
         * fool the state machine. */
        if (key_is_pressed(KEY_ID_POWER) == 0u)
        {
            io_printf("Runtime key: released after 4 s, power off\r\n");
            runtime_power_execute_shutdown(state);
        }
    }
}

static void runtime_power_task(void *arg)
{
    pwr_common_state_t *state = (pwr_common_state_t *)arg;

    /* Defer vserial access until CM3 has finished booting its SYS-line
     * handler.  Sending BW_M3A7_MSG_BATTERY_STATE too early (before CM3
     * is ready) can stall CP and, by extension, AP. */
    vTaskDelay(pwr_common_ms_to_ticks(2000u));

    io_printf("Runtime power: start normal-mode charge manager\r\n");

    /* one-time HW check: catch the "USB already plugged at boot" case
     * where CM3 won't send a CHARGER_STATE message (no transition). */
    runtime_power_sync_charger_boot(state);

    (void)pwr_common_request_battery(state);
    (void)pwr_common_request_ntc(state);
    state->last_battery_poll_tick = xTaskGetTickCount();

    for (;;)
    {
        pwr_common_process_rx_msgs(state);

        runtime_power_process_events(state);

        runtime_power_lowbatt_check(state);

        pwr_common_publish(state);

        {
            uint32_t poll_interval = state->charger_online
                                     ? RUNTIME_BATTERY_POLL_CHARGING_MS
                                     : ((s_lowbatt_pending != 0u)
                                        ? RUNTIME_LOWBATT_POLL_MS
                                        : RUNTIME_BATTERY_POLL_IDLE_MS);
            if (pwr_common_elapsed_ms(state->last_battery_poll_tick) >= poll_interval)
            {
                (void)pwr_common_request_battery(state);
                (void)pwr_common_request_ntc(state);
                state->last_battery_poll_tick = xTaskGetTickCount();
            }
        }

        runtime_power_shutdown_step(state);

        /* When a shutdown sequence is active, poll faster so that the
         * release-after-4 s case is detected with low latency.  Idle
         * cadence remains 1 s for charger/battery polling. */
        {
            uint32_t delay_ms = (s_shutdown_state != SHUTDOWN_STATE_IDLE)
                                 ? SHUTDOWN_POLL_INTERVAL_MS
                                 : 1000u;
            pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(delay_ms));
        }
    }
}

static void app_power_usb_event_cb(runtime_power_event_t evt,
                               const runtime_power_status_t *st,
                               void *user_data)
{
    (void)user_data;

    switch (evt)
    {
    case RUNTIME_POWER_EVT_BATTERY_UPDATE:
        // io_printf("[APP] Battery update, voltage=%lumV\r\n",
        //           (unsigned long)st->battery_mv);
        break;
    case RUNTIME_POWER_EVT_CHARGER_INSERT:
        // io_printf("[APP] USB inserted\r\n");
        break;
    case RUNTIME_POWER_EVT_CHARGER_REMOVE:
        // io_printf("[APP] USB removed\r\n");
        break;
    case RUNTIME_POWER_EVT_CHARGE_FULL:
        io_printf("[APP] charge full\r\n");
        break;
    case RUNTIME_POWER_EVT_CHARGE_RESTART:
        io_printf("[APP] voltage dropped, resume charging\r\n");
        break;
    default:
        break;
    }
}

BaseType_t runtime_power_start(void)
{
    pwr_common_state_t *state = &s_runtime_power;

    if (s_runtime_power_task != (TaskHandle_t)0)
    {
        return pdPASS;
    }

    (void)runtime_power_register_cb(app_power_usb_event_cb, NULL);

    s_boot_guard_tick = xTaskGetTickCount();

    key_set_long_press_ms(KEY_ID_POWER, RUNTIME_KEY_LONG_PRESS_MS);
    key_set_long_press_guard_ms(KEY_ID_POWER, RUNTIME_BOOT_GUARD_MS);
    (void)key_suppress_current_press(KEY_ID_POWER);

    (void)key_register_event_handler(KEY_ID_POWER, KEY_EVENT_SHORT,        runtime_key_short_handler_power,         (void *)0);
    (void)key_register_event_handler(KEY_ID_POWER, KEY_EVENT_LONG,         runtime_key_long_handler,                (void *)0);
    (void)key_register_event_handler(KEY_ID_POWER, KEY_EVENT_LONG_RELEASE, runtime_key_long_release_handler,        (void *)state);
    (void)key_register_event_handler(KEY_ID_POWER, KEY_EVENT_SHORT,
                                     runtime_key_short_handler_action, (void *)0);

    (void)key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_SHORT,        factory_key_short_handler,         (void *)0);
    (void)key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_LONG,         factory_key_long_handler,          (void *)0);
    (void)key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_LONG_RELEASE, factory_key_long_release_handler,  (void *)0);

    state->shared = getChipCommonMemShrCtrl();
    state->mode = PWR_COMMON_MODE_RUNTIME;
    pwr_common_reset_state(state);
    if (pwr_common_register_sys_comm(state) != 0)
    {
        return pdFAIL;
    }

    {
        BaseType_t rc = xTaskCreate(runtime_power_task,
                                    "pwrmon",
                                    PWR_COMMON_TASK_STACK_DEPTH,
                                    state,
                                    PWR_COMMON_TASK_PRIORITY,
                                    &s_runtime_power_task);

        if (rc != pdPASS)
        {
            pwr_common_unregister_sys_comm(state);
        }
        return rc;
    }
}
