/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : poweroff_charge.c
Description : Charging control while the system is powered off.
History:
***************************************************************************/

#include "poweroff_charge.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "basic_io.h"
#include "key.h"
#include "poweroff_charge_internal.h"
#include "runtime_power.h"
#include "usb_cdc_handle.h"

#ifndef pdMS_TO_TICKS
#define pdMS_TO_TICKS(xTimeInMs) ((TickType_t)((xTimeInMs) / portTICK_PERIOD_MS))
#endif

#ifndef ENABLE_U560_POWEROFF_CHARGE
#define ENABLE_U560_POWEROFF_CHARGE 1
#endif

static pwr_common_state_t s_poweroff_charge;
static TaskHandle_t s_poweroff_charge_task;
static volatile bool s_poff_key_exit;  /* set by key handler → break main loop */
static volatile bool s_normal_boot_pending;

TickType_t pwr_common_ms_to_ticks(uint32_t timeout_ms)
{
    TickType_t ticks = pdMS_TO_TICKS(timeout_ms);

    if ((timeout_ms != 0u) && (ticks == 0u))
    {
        ticks = 1u;
    }

    return ticks;
}

uint32_t pwr_common_elapsed_ms(TickType_t start_tick)
{
    return (uint32_t)((xTaskGetTickCount() - start_tick) * portTICK_PERIOD_MS);
}

uint32_t pwr_common_next_seq(pwr_common_state_t *state)
{
    state->seq++;
    if (state->seq == 0u)
    {
        state->seq++;
    }

    return state->seq;
}

static const char *poweroff_charge_poweron_type_name(pwr_on_type type)
{
    switch (type)
    {
    case PWR_RESET:
        return "normal-boot";
    case PWR_CHARGER:
        return "poweroff-charge";
    default:
        return "unknown";
    }
}

__attribute__((weak)) uint32_t pwr_common_battery_adc_to_mv(uint32_t adc)
{
    /* EVB default: 12-bit ADC, 9 V full scale. */
    return (uint32_t)(((uint64_t)adc * 9000u) / 8192u);
}

/* ── Board-level weak hooks: EVB defaults ─────────────────────────────── */
__attribute__((weak)) bool pwr_common_board_battery_present(const pwr_common_state_t *state)
{
    /* EVB default: NTC open-circuit reading (0xfff) means no battery. */
    return !(state->ntc_received &&
             (state->ntc_adc == PWR_COMMON_NTC_NO_BATTERY_ADC));
}

__attribute__((weak)) bool pwr_common_board_use_ntc_gate(void)
{
    /* EVB default: poweroff-charge must pass the NTC wait gate. */
    return true;
}

__attribute__((weak)) bool pwr_common_board_poweroff_adc_gate_ok(const uint32_t *samples,
                                                                 uint32_t count)
{
    uint32_t mn_mv = pwr_common_battery_adc_to_mv(samples[0u]);
    uint32_t mx_mv = mn_mv;
    uint32_t i;

    for (i = 1u; i < count; i++)
    {
        uint32_t mv = pwr_common_battery_adc_to_mv(samples[i]);

        if (mv < mn_mv)
        {
            mn_mv = mv;
        }
        if (mv > mx_mv)
        {
            mx_mv = mv;
        }
    }

    return (mx_mv - mn_mv) <= PWR_COMMON_ADC_GATE_SPREAD_MAX_MV;
}

uint32_t pwr_common_abs_diff(uint32_t a, uint32_t b)
{
    return (a > b) ? (a - b) : (b - a);
}

int pwr_common_charger_is_plugged(void)
{
    return (int)(io_in32(0x6010C000u + (uint32_t)CHARGER_PLUG_DETECT_IO * 4u) >> 31);
}

__attribute__((weak)) bool pwr_common_board_lowbatt_boot_gate_enabled(void)
{
    return false;
}

__attribute__((weak)) uint32_t pwr_common_board_lowbatt_boot_gate_mv(void)
{
    return 0u;
}

__attribute__((weak)) bool pwr_common_board_lowbatt_shutdown_enabled(const pwr_common_state_t *state)
{
    (void)state;
    return false;
}

__attribute__((weak)) uint32_t pwr_common_board_lowbatt_shutdown_mv(void)
{
    return 0u;
}

__attribute__((weak)) void pwr_common_board_lowbatt_warn_led(int on)
{
    (void)on;
}

void pwr_common_reset_state(pwr_common_state_t *state)
{
    volatile chip_common_mem_share_ctl_t *shared = state->shared;
    pwr_common_run_mode_t mode = state->mode;
    QueueHandle_t rx_queue = state->rx_queue;

    memset(state, 0, sizeof(*state));
    state->shared = shared;
    state->mode = mode;
    state->rx_queue = rx_queue;
    state->charger_online = (mode == PWR_COMMON_MODE_POWEROFF);
    state->charging = state->charger_online;
    state->battery_adc = PWR_COMMON_BATTERY_ADC_INVALID;
}

const char *pwr_common_log_prefix(const pwr_common_state_t *state)
{
    return (state->mode == PWR_COMMON_MODE_RUNTIME) ? "Runtime power" : "Poweroff charge";
}

bool pwr_common_shared_memory_valid(const volatile chip_common_mem_share_ctl_t *shared)
{
    return (shared != (const volatile chip_common_mem_share_ctl_t *)0) &&
           ((shared->magic_version & 0xffffff00u) == 0x5a5b5c00u);
}

int poweroff_charge_should_enter(void)
{
    static uint8_t s_type_logged;
    volatile chip_common_mem_share_ctl_t *shared = getChipCommonMemShrCtrl();

    if (!pwr_common_shared_memory_valid(shared))
    {
        return 0;
    }

    if (s_type_logged == 0u)
    {
        s_type_logged = 1u;
        io_printf("Poweroff charge: shared poweron_type=%ld (%s)\r\n",
                  (long)shared->poweron_type,
                  poweroff_charge_poweron_type_name((pwr_on_type)shared->poweron_type));
    }

    io_printf("Poweroff charge: force normal boot (ENABLE_U560_POWEROFF_CHARGE=0)\r\n");

    return (shared->poweron_type == PWR_CHARGER) ? 1 : 0;
}

static bool poweroff_charge_payload_words(const void *payload, uint16_t len, bw_m3a7_msg_3u32_t *words)
{
    memset(words, 0, sizeof(*words));

    if ((payload == (const void *)0) || (len == 0u))
    {
        return false;
    }

    if (len >= sizeof(*words))
    {
        memcpy(words, payload, sizeof(*words));
        return true;
    }

    if (len >= sizeof(uint32_t))
    {
        memcpy(&words->para0, payload, sizeof(words->para0));
        return true;
    }

    if (len >= sizeof(uint16_t))
    {
        uint16_t value;

        memcpy(&value, payload, sizeof(value));
        words->para0 = value;
        return true;
    }

    words->para0 = *(const uint8_t *)payload;
    return true;
}

static int poweroff_charge_send_frame(uint16_t type, const void *payload, uint16_t len, uint32_t timeout_ms)
{
    if (ap2syscore_comm_write_msg_wait(type, payload, len, timeout_ms) != 0)
    {
        return -2;
    }
    return 0;
}

static int poweroff_charge_send_3u32_async(pwr_common_state_t *state,
                       uint16_t type,
                       uint32_t para0,
                       uint32_t para1,
                       uint32_t para2)
{
    bw_m3a7_msg_3u32_t payload;
    int ret;

    payload.para0 = para0;
    payload.para1 = para1;
    payload.para2 = para2;

    ret = poweroff_charge_send_frame(type, &payload, (uint16_t)sizeof(payload), PWR_COMMON_SYS_COMM_TIMEOUT_MS);
    if (ret != 0)
    {
        io_printf("%s: send type=0x%04lx failed ret=%ld\r\n",
                  pwr_common_log_prefix(state),
                  (unsigned long)type,
                  (long)ret);
    }

    (void)state;
    return ret;
}

int pwr_common_send_pwroff_reset(pwr_common_state_t *state, uint32_t action)
{
    uint32_t seq = pwr_common_next_seq(state);

    io_printf("%s: send PWROFF_RESET_CTRL action=%lu seq=%lu\r\n",
              pwr_common_log_prefix(state),
              (unsigned long)action,
              (unsigned long)seq);

    return poweroff_charge_send_3u32_async(state, BW_M3A7_MSG_PWROFF_RESET_CTRL, action, seq, 0u);
}

int pwr_common_send_reset_no_state(uint32_t action)
{
    bw_m3a7_msg_3u32_t payload;

    io_printf("reset_no_state: send PWROFF_RESET_CTRL action=%lu\r\n",
              (unsigned long)action);

    payload.para0 = action;
    payload.para1 = 0u;   /* seq, 无状态时固定填 0 */
    payload.para2 = 0u;

    return poweroff_charge_send_frame(BW_M3A7_MSG_PWROFF_RESET_CTRL,
                                      &payload, (uint16_t)sizeof(payload),
                                      PWR_COMMON_SYS_COMM_TIMEOUT_MS);
}

int pwr_common_request_battery(pwr_common_state_t *state)
{
    uint32_t seq = pwr_common_next_seq(state);
    int ret;

    ret = poweroff_charge_send_3u32_async(state, BW_M3A7_MSG_BATTERY_STATE, 0u, seq, 0u);

    return ret;
}

int pwr_common_request_ntc(pwr_common_state_t *state)
{
    uint32_t seq = pwr_common_next_seq(state);

    return poweroff_charge_send_3u32_async(state, BW_M3A7_MSG_BATTERY_NTC_STATE, 0u, seq, 0u);
}

void pwr_common_update_battery(pwr_common_state_t *state, uint32_t adc, const char *source)
{
    state->battery_adc = adc;
    state->battery_mv = pwr_common_battery_adc_to_mv(adc);

    /* Battery presence is board-specific (NTC on EVB, ADC validity on
     * boards without NTC such as L818). */
    if (!pwr_common_board_battery_present(state))
    {
        state->battery_valid = false;
        pwr_common_on_battery_updated(state);
        return;
    }

    state->battery_valid = true;
    (void)source;

    if (state->mode == PWR_COMMON_MODE_POWEROFF)
    {
        io_printf("%s: battery adc=%lu voltage=%lumV ntc=%lu charger=%s charging=%s%s\r\n",
                  pwr_common_log_prefix(state),
                  (unsigned long)adc,
                  (unsigned long)state->battery_mv,
                  (unsigned long)state->ntc_adc,
                  state->charger_online ? "online" : "offline",
                  (state->charger_online && !state->charge_stopped) ? "yes" : "no",
                  state->charge_stopped ? " full" : "");
    }

    pwr_common_on_battery_updated(state);
}

/* 默认弱空实现: poweroff-charge 模式下无需通知上层。
 * runtime 模式由 runtime_power.c 提供强符号覆盖。 */
__attribute__((weak)) void pwr_common_on_battery_updated(const pwr_common_state_t *state)
{
    (void)state;
}

/* ── Mode-agnostic state snapshot ─────────────────────────────────────── */
static pwr_common_state_t s_pwr_common_snapshot;
static volatile uint8_t   s_pwr_common_snapshot_valid;

void pwr_common_publish(const pwr_common_state_t *state)
{
    if (state == (const pwr_common_state_t *)0)
    {
        return;
    }

    taskENTER_CRITICAL();
    s_pwr_common_snapshot       = *state;
    s_pwr_common_snapshot_valid = 1u;
    taskEXIT_CRITICAL();
}

int pwr_common_get_snapshot(pwr_common_state_t *out)
{
    if (out == (pwr_common_state_t *)0)
    {
        return -1;
    }

    if (s_pwr_common_snapshot_valid == 0u)
    {
        return -1;
    }

    taskENTER_CRITICAL();
    *out = s_pwr_common_snapshot;
    taskEXIT_CRITICAL();

    return 0;
}

void pwr_common_handle_frame(pwr_common_state_t *state, uint16_t type, const void *payload, uint16_t len)
{
    bw_m3a7_msg_3u32_t words;
    uint32_t value;

    if ((state->mode == PWR_COMMON_MODE_RUNTIME) &&
        ((type == BW_M3A7_MSG_ACK) || (type == BW_M3A7_MSG_PING) || (type == BW_M3A7_MSG_PONG)))
    {
        return;
    }

    if (!poweroff_charge_payload_words(payload, len, &words))
    {
        return;
    }

    switch (type)
    {
    case BW_M3A7_MSG_ACK:
        io_printf("%s: ack req=0x%04lx status=%lu seq=%lu detail=0x%08lx\r\n",
                  pwr_common_log_prefix(state),
                  (unsigned long)(words.para0 & 0xffffu),
                  (unsigned long)((words.para0 >> 16) & 0xffffu),
                  (unsigned long)words.para1,
                  (unsigned long)words.para2);
        break;

    case BW_M3A7_MSG_CHARGER_STATE:
        value = words.para0;
        state->charger_online = (value == CHARGER_ON);
        if (state->mode == PWR_COMMON_MODE_POWEROFF)
        {
            io_printf("%s: charger state=%lu (%s)\r\n",
                      pwr_common_log_prefix(state),
                      (unsigned long)value,
                      state->charger_online ? "online" : "offline");
        }
        state->pending_charger_state_changed = true;
        if (value == CHARGER_OFF)
        {
            state->pending_charger_removed = true;
        }

        if(state->mode == PWR_COMMON_MODE_RUNTIME)
        {
            usb_hotplug_on_event(value);
        }

        break;

    case BW_M3A7_MSG_BATTERY_STATE:
        state->battery_sample_cnt++;
        pwr_common_update_battery(state, words.para0, "event");
        break;

    case BW_M3A7_MSG_BATTERY_NTC_STATE:
    {
        bool was_no_battery = state->ntc_received &&
                              (state->ntc_adc == PWR_COMMON_NTC_NO_BATTERY_ADC);

        state->ntc_adc      = words.para0;
        state->ntc_received = true;

        if ((state->mode == PWR_COMMON_MODE_RUNTIME) &&
            pwr_common_board_use_ntc_gate() &&
            (words.para0 == PWR_COMMON_NTC_NO_BATTERY_ADC))
        {
            if (!was_no_battery)
            {
                io_printf("%s: power supply (no battery, ntc=0x%lx)\r\n",
                          pwr_common_log_prefix(state),
                          (unsigned long)words.para0);
            }
        }

        if ((state->mode == PWR_COMMON_MODE_RUNTIME) &&
            (state->battery_adc != PWR_COMMON_BATTERY_ADC_INVALID))
        {
            pwr_common_update_battery(state, state->battery_adc, "ntc-ready");
        }
        break;
    }

    default:
        break;
    }
}

static void prvPwrCommonSysMsgHandler(uint16_t type,
                                      const void *payload,
                                      uint16_t len,
                                      void *ctx)
{
    pwr_common_state_t *state = (pwr_common_state_t *)ctx;
    pwr_common_rx_msg_t msg;

    if ((state == (pwr_common_state_t *)0) ||
        (state->rx_queue == (QueueHandle_t)0) ||
        (len > sizeof(msg.payload)))
    {
        return;
    }

    msg.type = type;
    msg.len = len;
    if (len != 0u)
    {
        memcpy(msg.payload, payload, len);
    }
    (void)xQueueSend(state->rx_queue, &msg, 0u);
}

void pwr_common_unregister_sys_comm(pwr_common_state_t *state)
{
    if (state == (pwr_common_state_t *)0)
    {
        return;
    }

    (void)ap2syscore_comm_unregister_client(AP2SYSCORE_COMM_CLIENT_POWER);
}

int pwr_common_register_sys_comm(pwr_common_state_t *state)
{
    int rc;

    if (state == (pwr_common_state_t *)0)
    {
        return -1;
    }

    if (state->rx_queue == (QueueHandle_t)0)
    {
        state->rx_queue = xQueueCreate(PWR_COMMON_RX_QUEUE_LEN, sizeof(pwr_common_rx_msg_t));
        if (state->rx_queue == (QueueHandle_t)0)
        {
            return -2;
        }
    }
    (void)xQueueReset(state->rx_queue);

    rc = ap2syscore_comm_register_client(AP2SYSCORE_COMM_CLIENT_POWER,
                                         prvPwrCommonSysMsgHandler,
                                         state);
    if (rc != 0)
    {
        return rc;
    }

    if (state->mode == PWR_COMMON_MODE_POWEROFF)
    {
        rc = ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                                       BW_M3A7_MSG_ACK);
        if (rc != 0)
        {
            goto failed;
        }
    }

    rc = ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                                   BW_M3A7_MSG_CHARGER_STATE);
    if (rc != 0)
    {
        goto failed;
    }
    rc = ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                                   BW_M3A7_MSG_BATTERY_STATE);
    if (rc != 0)
    {
        goto failed;
    }
    rc = ap2syscore_comm_subscribe(AP2SYSCORE_COMM_CLIENT_POWER,
                                   BW_M3A7_MSG_BATTERY_NTC_STATE);
    if (rc == 0)
    {
        return 0;
    }

failed:
    pwr_common_unregister_sys_comm(state);
    return rc;
}

void pwr_common_process_rx_msgs(pwr_common_state_t *state)
{
    pwr_common_rx_msg_t msg;

    if ((state == (pwr_common_state_t *)0) || (state->rx_queue == (QueueHandle_t)0))
    {
        return;
    }

    while (xQueueReceive(state->rx_queue, &msg, 0u) == pdPASS)
    {
        pwr_common_handle_frame(state, msg.type, msg.payload, msg.len);
    }
}

void pwr_common_wait_rx_msg(pwr_common_state_t *state, TickType_t timeout)
{
    pwr_common_rx_msg_t msg;

    if ((state == (pwr_common_state_t *)0) || (state->rx_queue == (QueueHandle_t)0))
    {
        vTaskDelay(timeout);
        return;
    }

    if (xQueueReceive(state->rx_queue, &msg, timeout) == pdPASS)
    {
        pwr_common_handle_frame(state, msg.type, msg.payload, msg.len);
        pwr_common_process_rx_msgs(state);
    }
}

bool pwr_common_battery_full_or_stable(pwr_common_state_t *state, uint32_t full_mv)
{
    (void)full_mv;  /* 不再依赖固定阈值, 改用电压趋稳判定 */

    /* 未进入稳定判定时, 电压需达到进入门槛(4100)才开始计时 */
    if (state->stable_start_tick == 0u)
    {
        if (state->battery_mv < PWR_COMMON_FULL_MIN_MV)
        {
            state->stable_base_mv = state->battery_mv;
            return false;
        }
        /* 达到门槛, 初始化基准并开始计时 */
        state->stable_base_mv    = state->battery_mv;
        state->stable_start_tick = xTaskGetTickCount();
        return false;
    }

    /* 已进入稳定判定后, 电压需跌破退出阈值(4050)才清除计时 (滞后防抖,
     * 避免4100附近的小波动反复重置计时器) */
    if (state->battery_mv < PWR_COMMON_FULL_EXIT_MV)
    {
        state->stable_base_mv    = state->battery_mv;
        state->stable_start_tick = 0u;
        return false;
    }

    /* 电压波动超出 ±50mV 窗口, 重置基准重新计时 */
    if (pwr_common_abs_diff(state->battery_mv, state->stable_base_mv) > PWR_COMMON_STABLE_DELTA_MV)
    {
        state->stable_base_mv    = state->battery_mv;
        state->stable_start_tick = xTaskGetTickCount();
        return false;
    }

    /* 在 ±50mV 窗口内持续稳定满 2 分钟即认为充满 */
    return pwr_common_elapsed_ms(state->stable_start_tick) >= PWR_COMMON_FULL_STABLE_MS;
}

static int poweroff_charge_process_events(pwr_common_state_t *state)
{
    if (state->pending_charger_removed)
    {
        state->pending_charger_removed = false;
        io_printf("Poweroff charge: charger removed, power off\r\n");
        return (pwr_common_send_pwroff_reset(state, SYS_POWER_OFF) == 0) ? 1 : 0;
    }

    if (state->battery_valid)
    {
        if (!state->charge_stopped &&
            pwr_common_battery_full_or_stable(state, PWR_COMMON_DEFAULT_FULL_MV))
        {
            io_printf("Poweroff charge: charge complete adc=%lu voltage=%lumV stable_base=%lumV stable_ms=%lu\r\n",
                      (unsigned long)state->battery_adc,
                      (unsigned long)state->battery_mv,
                      (unsigned long)state->stable_base_mv,
                      (unsigned long)((state->stable_start_tick != 0u) ? pwr_common_elapsed_ms(state->stable_start_tick) : 0u));
            io_printf("Poweroff charge: charger disable hook skipped, CM3 owns charger\r\n");
            state->charge_stopped = true;
        }

        if (state->charge_stopped && (state->battery_mv < PWR_COMMON_DEFAULT_RESTART_MV))
        {
            io_printf("Poweroff charge: battery below restart adc=%lu voltage=%lumV restart=%lumV\r\n",
                      (unsigned long)state->battery_adc,
                      (unsigned long)state->battery_mv,
                      (unsigned long)PWR_COMMON_DEFAULT_RESTART_MV);
            io_printf("Poweroff charge: charger enable hook skipped, CM3 owns charger\r\n");
            state->charge_stopped = false;
            state->stable_base_mv = state->battery_mv;
            state->stable_start_tick = 0u;
        }
    }

    return 0;
}

static void prvRequestNormalBoot(pwr_common_state_t *state)
{
    io_printf("Poweroff charge: local key long press, request normal boot\r\n");

    /*
     * Clean up the GPIO + GIC interrupt state BEFORE asking CM3 to
     * reset us.  The key-press that triggered this handler has left
     * pending interrupt bits in both the GPIO controller and the GIC.
     * If we don't wipe them now they survive the warm reboot and
     * prevent any future key events from being recognised.  Tear down
     * ALL keys (power + factory reset) since both share the same GIC
     * IRQ line and we're about to reboot anyway.
     */
    key_deinit_all();

    if (pwr_common_send_pwroff_reset(state, RESET_NORMAL) == 0)
    {
        s_poff_key_exit = true;
    }
}

void poweroff_charge_request_normal_boot(void)
{
    taskENTER_CRITICAL();
    s_normal_boot_pending = true;
    taskEXIT_CRITICAL();
}

/* ── Key event handler for power-off charging mode ─────────────────── */
static void poweroff_charge_key_long_handler(void *ctx)
{
    prvRequestNormalBoot((pwr_common_state_t *)ctx);
}


static void poweroff_charge_task(void *arg)
{
    pwr_common_state_t *state = (pwr_common_state_t *)arg;

    io_printf("Poweroff charge: enter FreeRTOS power-off charging flow\r\n");

    (void)pwr_common_send_pwroff_reset(state, RESET_NORMAL);
    for (;;)
    {
        pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(1000u));
    }

    (void)key_register_event_handler(KEY_ID_POWER,
                                     KEY_EVENT_LONG,
                                     poweroff_charge_key_long_handler,
                                     state);

    (void)key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_SHORT,
                                     factory_key_short_handler, (void *)0);
    (void)key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_LONG,
                                     factory_key_long_handler, (void *)0);
    (void)key_register_event_handler(KEY_ID_FACTORY_RESET, KEY_EVENT_LONG_RELEASE,
                                     factory_key_long_release_handler, (void *)0);

    (void)pwr_common_request_battery(state);
    (void)pwr_common_request_ntc(state);
    state->last_battery_poll_tick = xTaskGetTickCount();

    /* NTC gate: boards with NTC (EVB) must confirm battery presence before
     * entering the charge loop; boards without NTC skip it entirely. */
    if (pwr_common_board_use_ntc_gate())
    {
        TickType_t start_tick = xTaskGetTickCount();
        while (!state->ntc_received &&
               (pwr_common_elapsed_ms(start_tick) < PWR_COMMON_NTC_WAIT_TIMEOUT_MS))
        {
            pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(PWR_COMMON_EVENT_POLL_DELAY_MS));
        }

        if (!state->ntc_received)
        {
            io_printf("Poweroff charge: NTC no response, assume no battery, reboot normal\r\n");
            (void)pwr_common_send_pwroff_reset(state, RESET_NORMAL);
            for (;;)
            {
                pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(1000u));
            }
        }

        if (state->ntc_adc == PWR_COMMON_NTC_NO_BATTERY_ADC)
        {
            io_printf("Poweroff charge: NTC adc=0x%lx (no battery), reboot normal\r\n",
                      (unsigned long)state->ntc_adc);
            (void)pwr_common_send_pwroff_reset(state, RESET_NORMAL);
            for (;;)
            {
                pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(1000u));
            }
        }

        io_printf("Poweroff charge: NTC adc=%lu, battery present, continue\r\n",
                  (unsigned long)state->ntc_adc);
    }
    else
    {
        uint32_t samples[PWR_COMMON_ADC_GATE_SAMPLES];
        uint32_t got = 0u;
        uint32_t below_min = 0u;
        uint32_t i;
        bool all_valid = true;

        for (i = 0u; i < PWR_COMMON_ADC_GATE_SAMPLES; i++)
        {
            uint32_t prev_adc = state->battery_adc;
            TickType_t wait_start = xTaskGetTickCount();

            (void)pwr_common_request_battery(state);

            while ((state->battery_adc == prev_adc) &&
                   (pwr_common_elapsed_ms(wait_start) < PWR_COMMON_ADC_GATE_PERIOD_MS))
            {
                pwr_common_wait_rx_msg(state,
                                       pwr_common_ms_to_ticks(PWR_COMMON_EVENT_POLL_DELAY_MS));
            }

            if (state->battery_adc == PWR_COMMON_BATTERY_ADC_INVALID)
            {
                all_valid = false;
                break;
            }
            samples[got++] = state->battery_adc;

            if (pwr_common_battery_adc_to_mv(state->battery_adc) < PWR_COMMON_ADC_GATE_MIN_MV)
            {
                below_min++;
                if (below_min >= 2u)
                {
                    break;
                }
            }
            else
            {
                below_min = 0u;
            }
        }

        if (!all_valid || (below_min >= 2u) ||
            !pwr_common_board_poweroff_adc_gate_ok(samples, got))
        {
            io_printf("Poweroff charge: battery not present (adc=%lu, %u samples), reboot normal\r\n",
                      (unsigned long)state->battery_adc, (unsigned)got);
            (void)pwr_common_send_pwroff_reset(state, RESET_NORMAL);
            for (;;)
            {
                pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(1000u));
            }
        }

        io_printf("Poweroff charge: battery present (adc=%lu, %u stable samples), continue\r\n",
                  (unsigned long)state->battery_adc, (unsigned)got);
    }

    for (;;)
    {
        int ret;
        bool xNormalBootPending;

        pwr_common_process_rx_msgs(state);
        pwr_common_publish(state);

        taskENTER_CRITICAL();
        xNormalBootPending = s_normal_boot_pending;
        s_normal_boot_pending = false;
        taskEXIT_CRITICAL();
        if (xNormalBootPending)
        {
            prvRequestNormalBoot(state);
        }

        if (s_poff_key_exit)
        {
            break;
        }

        ret = poweroff_charge_process_events(state);
        if (ret > 0)
        {
            break;
        }

        if (pwr_common_shared_memory_valid(state->shared) &&
            (state->shared->poweron_type == PWR_RESET))
        {
            io_printf("Poweroff charge: shared poweron_type changed to %ld (%s)\r\n",
                      (long)state->shared->poweron_type,
                      poweroff_charge_poweron_type_name((pwr_on_type)state->shared->poweron_type));
            break;
        }

        if (pwr_common_elapsed_ms(state->last_battery_poll_tick) >= PWR_COMMON_BATTERY_POLL_INTERVAL_MS)
        {
            (void)pwr_common_request_battery(state);
            (void)pwr_common_request_ntc(state);
            state->last_battery_poll_tick = xTaskGetTickCount();
        }

        pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(PWR_COMMON_EVENT_POLL_DELAY_MS));
    }

    io_printf("Poweroff charge: waiting for CM3 power/reset control\r\n");
    for (;;)
    {
        pwr_common_wait_rx_msg(state, pwr_common_ms_to_ticks(1000u));
    }
}

BaseType_t poweroff_charge_start(void)
{
    pwr_common_state_t *state = &s_poweroff_charge;

    if (s_poweroff_charge_task != (TaskHandle_t)0)
    {
        return pdPASS;
    }

    state->shared = getChipCommonMemShrCtrl();
    state->mode = PWR_COMMON_MODE_POWEROFF;
    pwr_common_reset_state(state);
    if (pwr_common_register_sys_comm(state) != 0)
    {
        return pdFAIL;
    }

    {
        BaseType_t rc = xTaskCreate(poweroff_charge_task,
                                    "pwrchg",
                                    PWR_COMMON_TASK_STACK_DEPTH,
                                    state,
                                    PWR_COMMON_TASK_PRIORITY,
                                    &s_poweroff_charge_task);

        if (rc != pdPASS)
        {
            pwr_common_unregister_sys_comm(state);
        }
        return rc;
    }
}
