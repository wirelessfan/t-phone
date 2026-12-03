/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : poweroff_charge_internal.h
Description : Internal helpers for battery and charging control.
History:
***************************************************************************/

#ifndef POWEROFF_CHARGE_INTERNAL_H
#define POWEROFF_CHARGE_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include "ap2syscore_comm.h"
#include "mem_share.h"


#define PWR_COMMON_TASK_STACK_DEPTH          (configMINIMAL_STACK_SIZE * 4u)
#define PWR_COMMON_TASK_PRIORITY             2u
#define PWR_COMMON_BATTERY_POLL_INTERVAL_MS  10000u
#define PWR_COMMON_EVENT_POLL_DELAY_MS       100u
#define PWR_COMMON_SYS_COMM_TIMEOUT_MS       1000u
#define PWR_COMMON_DEFAULT_FULL_MV           4200u

#ifndef PWR_COMMON_DEFAULT_RESTART_MV
#define PWR_COMMON_DEFAULT_RESTART_MV        4050u  /* 充满后电压回落到此值以下恢复充电 */
#endif
#ifndef PWR_COMMON_FULL_MIN_MV
#define PWR_COMMON_FULL_MIN_MV               4100u  /* 进入稳定判定所需的最低电压(进入门槛) */
#endif
#ifndef PWR_COMMON_FULL_EXIT_MV
#define PWR_COMMON_FULL_EXIT_MV              4050u  /* 跌破此值才清除稳定判定(退出阈值, 滞后防抖) */
#endif
#ifndef PWR_COMMON_NEAR_FULL_MV
#define PWR_COMMON_NEAR_FULL_MV              4180u
#endif
#ifndef PWR_COMMON_FULL_STABLE_MS
#define PWR_COMMON_FULL_STABLE_MS            120000u  /* 稳定持续时间(2分钟) */
#endif
#ifndef PWR_COMMON_STABLE_DELTA_MV
#define PWR_COMMON_STABLE_DELTA_MV           50u      /* 稳定窗口允许的电压波动 */
#endif

#ifndef PWR_COMMON_ADC_GATE_SAMPLES
#define PWR_COMMON_ADC_GATE_SAMPLES          10u
#endif
#ifndef PWR_COMMON_ADC_GATE_PERIOD_MS
#define PWR_COMMON_ADC_GATE_PERIOD_MS        500u
#endif
#ifndef PWR_COMMON_ADC_GATE_SPREAD_MAX_MV
#define PWR_COMMON_ADC_GATE_SPREAD_MAX_MV    200u
#endif
#ifndef PWR_COMMON_ADC_GATE_MIN_MV
#define PWR_COMMON_ADC_GATE_MIN_MV           3000u
#endif
#define PWR_COMMON_BATTERY_ADC_INVALID       0xffffffffu
#define PWR_COMMON_RX_QUEUE_LEN               8u
#define PWR_COMMON_RX_PAYLOAD_MAX             sizeof(bw_m3a7_msg_ack_t)
#define PWR_COMMON_NTC_NO_BATTERY_ADC        0xfffU /* NTC 无电池时的固定读数 */
#define PWR_COMMON_NTC_WAIT_TIMEOUT_MS       1000u  /* 关机充电首次 NTC 等待超时 */

typedef enum
{
    PWR_COMMON_MODE_POWEROFF = 0,
    PWR_COMMON_MODE_RUNTIME,
} pwr_common_run_mode_t;

typedef struct
{
    uint16_t type;
    uint16_t len;
    uint8_t payload[PWR_COMMON_RX_PAYLOAD_MAX];
} pwr_common_rx_msg_t;

typedef struct
{
    volatile chip_common_mem_share_ctl_t *shared;
    pwr_common_run_mode_t mode;
    bool battery_valid;
    bool charger_online;
    bool charging;
    bool charge_stopped;
    bool pending_charger_removed;
    bool pending_charger_state_changed;
    bool poweroff_requested;
    uint32_t battery_adc;
    uint32_t battery_mv;
    uint32_t ntc_adc;
    bool     ntc_received;
    uint32_t stable_base_mv;
    TickType_t last_battery_poll_tick;
    TickType_t stable_start_tick;
    uint32_t seq;
    uint32_t battery_sample_cnt;
    QueueHandle_t rx_queue;
} pwr_common_state_t;

TickType_t pwr_common_ms_to_ticks(uint32_t timeout_ms);
uint32_t pwr_common_elapsed_ms(TickType_t start_tick);
uint32_t pwr_common_next_seq(pwr_common_state_t *state);
const char *pwr_common_log_prefix(const pwr_common_state_t *state);
uint32_t pwr_common_battery_adc_to_mv(uint32_t adc);
uint32_t pwr_common_abs_diff(uint32_t a, uint32_t b);
int pwr_common_charger_is_plugged(void);
bool pwr_common_shared_memory_valid(const volatile chip_common_mem_share_ctl_t *shared);
void pwr_common_reset_state(pwr_common_state_t *state);

int pwr_common_send_pwroff_reset(pwr_common_state_t *state, uint32_t action);
int pwr_common_send_reset_no_state(uint32_t action);
int pwr_common_request_battery(pwr_common_state_t *state);
int pwr_common_request_ntc(pwr_common_state_t *state);
void pwr_common_update_battery(pwr_common_state_t *state, uint32_t adc, const char *source);
int pwr_common_register_sys_comm(pwr_common_state_t *state);
void pwr_common_unregister_sys_comm(pwr_common_state_t *state);
void pwr_common_process_rx_msgs(pwr_common_state_t *state);
void pwr_common_wait_rx_msg(pwr_common_state_t *state, TickType_t timeout);
bool pwr_common_battery_full_or_stable(pwr_common_state_t *state, uint32_t full_mv);
void pwr_common_handle_frame(pwr_common_state_t *state, uint16_t type, const void *payload, uint16_t len);

void pwr_common_publish(const pwr_common_state_t *state);
int  pwr_common_get_snapshot(pwr_common_state_t *out); /* 0=valid, -1=no data yet */
bool pwr_common_board_battery_present(const pwr_common_state_t *state);
bool pwr_common_board_use_ntc_gate(void);
bool pwr_common_board_poweroff_adc_gate_ok(const uint32_t *samples, uint32_t count);

bool pwr_common_board_lowbatt_boot_gate_enabled(void);
uint32_t pwr_common_board_lowbatt_boot_gate_mv(void);
bool pwr_common_board_lowbatt_shutdown_enabled(const pwr_common_state_t *state);
uint32_t pwr_common_board_lowbatt_shutdown_mv(void);
void pwr_common_board_lowbatt_warn_led(int on);

void pwr_common_on_battery_updated(const pwr_common_state_t *state);

#endif /* POWEROFF_CHARGE_INTERNAL_H */
