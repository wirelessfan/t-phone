/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : runtime_power.h
Description : Runtime power status and change notifications.
History:
***************************************************************************/

#ifndef RUNTIME_POWER_H
#define RUNTIME_POWER_H

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"

typedef enum
{
    RUNTIME_POWER_EVT_BATTERY_UPDATE,   /* 电量更新 (周期/事件触发) */
    RUNTIME_POWER_EVT_CHARGER_INSERT,   /* USB 插入 */
    RUNTIME_POWER_EVT_CHARGER_REMOVE,   /* USB 拔出 */
    RUNTIME_POWER_EVT_CHARGE_FULL,      /* 充满 */
    RUNTIME_POWER_EVT_CHARGE_RESTART,   /* 电压跌落, 恢复充电 */
} runtime_power_event_t;

typedef struct
{
    bool     battery_status_valid;  /* true after the first battery ADC sample */
    bool     battery_present;       /* true=电池模式, false=电源模式(无电池) */
    uint32_t battery_mv;            /* 电池电压 mV, 0 表示无效 */
    uint32_t battery_adc;           /* 电池 ADC 原始值 */
    uint32_t ntc_adc;               /* NTC ADC 原始值 */
    bool     charger_online;        /* USB 是否在线 */
    bool     charging;              /* 是否正在充电 */
    bool     charge_full;           /* 是否已充满 */
    uint8_t  battery_percent;       /* 电池电量百分比 0~100, 0 表示无效 */
    uint32_t battery_sample_cnt;
} runtime_power_status_t;

typedef void (*runtime_power_cb_t)(runtime_power_event_t evt,
                                   const runtime_power_status_t *st,
                                   void *user_data);

int runtime_power_register_cb(runtime_power_cb_t cb, void *user_data);

int runtime_power_unregister_cb(void);

int runtime_power_get_status(runtime_power_status_t *st);

uint8_t runtime_power_percent_from_mv(uint32_t mv, bool charging);

/* 电压-电量百分比阶梯表 (板级属性: 电池满充电压/OCV 曲线不同)。
 * weak 默认 = EVB 4.2V 表; 产品用强符号覆盖 (见 l818_power.c)。
 * 表必须按 mv 降序排列。 */
typedef struct
{
    uint32_t mv;
    uint8_t  percent;
} battery_mv_percent_point_t;

const battery_mv_percent_point_t *runtime_power_board_percent_table(size_t *count);

BaseType_t runtime_power_start(void);
void runtime_power_request_shutdown(void);

int factory_reset_mark_pending(void);
void factory_reset_reboot(void);

/*
 * TEMPORARY: 
 * Factory-reset key event handlers.
 * Exposed so they can be registered in BOTH runtime and power-off-charging
 * modes — factory reset must work regardless of the boot mode.
 */
void factory_key_short_handler(void *ctx);
void factory_key_long_handler(void *ctx);
void factory_key_long_release_handler(void *ctx);

#define CHARGER_PLUG_DETECT_IO    59

#endif /* RUNTIME_POWER_H */
