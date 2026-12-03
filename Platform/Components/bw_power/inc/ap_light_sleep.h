/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_light_sleep.h
Description : AP light sleep control.
History:
***************************************************************************/

#ifndef AP_LIGHT_SLEEP_H
#define AP_LIGHT_SLEEP_H

#include <stdint.h>

int ap_light_sleep_is_supported(void);
void ap_light_sleep_init(void);
void ap_light_sleep_enter(uint32_t expected_idle_ticks);
int ap_light_sleep_cm3_enabled(void);
void ap_light_sleep_set_cm3_enabled(uint32_t enabled);

#endif /* AP_LIGHT_SLEEP_H */
