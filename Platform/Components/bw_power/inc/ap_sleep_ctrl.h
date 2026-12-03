/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_sleep_ctrl.h
Description : AP sleep state management.
History:
***************************************************************************/

#ifndef AP_SLEEP_CTRL_H
#define AP_SLEEP_CTRL_H

#include <stddef.h>
#include <stdint.h>

#include "ap_sleep_common.h"

#define AP_SLEEP_CTRL_FLAG_TICKLESS    (1u << 0)
#define AP_SLEEP_CTRL_FLAG_LIGHT_SLEEP (1u << 1)
#define AP_SLEEP_CTRL_FLAG_DEEP_SLEEP  (1u << 2)
/* Local A7 light sleep is enabled independently of optional CM3 requests. */
#define AP_SLEEP_CTRL_FLAG_DEFAULT     (AP_SLEEP_CTRL_FLAG_TICKLESS | AP_SLEEP_CTRL_FLAG_LIGHT_SLEEP)

typedef enum
{
    AP_SLEEP_IDLE_NORMAL = 0,
    AP_SLEEP_IDLE_LIGHT,
    AP_SLEEP_IDLE_DEEP,
} ap_sleep_idle_mode_t;

int ap_sleep_init(void);
int ap_sleep_is_ready(void);
uint32_t ap_rtc_current(void);
void ap_sleep_reset_state(void);
void ap_period_sleep_set(uint32_t period_ms, uint32_t loop_count);
void ap_period_sleep_disable(void);
void ap_sleep_idle_maintenance(void);
void ap_sleep_idle_service(void);
void ap_sleep_ctrl_set_flags(uint32_t flags);
uint32_t ap_sleep_ctrl_get_flags(void);
int ap_sleep_tickless_idle_enabled(void);
int ap_sleep_light_sleep_enabled(void);
int ap_sleep_deep_sleep_enabled(void);
ap_sleep_idle_mode_t ap_sleep_select_idle_mode(uint32_t expected_idle_ticks);
int ap_sleep_tickless_deep_sleep(uint32_t expected_idle_ticks);

size_t ap_sleep_format_ctx(char *buf, size_t len);
size_t ap_sleep_format_dump(char *buf, size_t len, uint32_t offset_bytes, uint32_t word_count);
void ap_sleep_sentinel_set(uint32_t control);
void ap_sleep_sentinel_get(uint32_t *control_out, uint32_t *state_out, uint32_t *hits_out);

#endif /* AP_SLEEP_CTRL_H */
