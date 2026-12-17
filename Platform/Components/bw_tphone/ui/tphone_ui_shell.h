/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_ui_shell.h
Description : Shared chrome (status bar, viewport, softkeys) for U560 T-Phone.
***************************************************************************/
#ifndef TPHONE_UI_SHELL_H
#define TPHONE_UI_SHELL_H

#include "tphone_eventbus.h"
#include "tphone_page_mgr.h"
#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void tphone_ui_shell_init(void *lv_group);
void tphone_ui_shell_on_key(uint16_t keycode, uint8_t pressed);
void tphone_ui_shell_tick_1s(uint32_t uptime_secs);

void tphone_shell_set_softkeys(const char *lsk, const char *mid, const char *rsk);
void tphone_shell_refresh_statusbar(void);

/* Page registration hooks implemented in individual page_*.c modules */
void tphone_page_idle_register(void);
void tphone_page_dialer_register(void);
void tphone_page_incall_register(void);
void tphone_page_menu_register(void);
void tphone_page_pb_register(void);
void tphone_page_cl_register(void);
void tphone_page_sms_register(void);
void tphone_page_settings_register(void);

#ifdef __cplusplus
}
#endif

#endif /* TPHONE_UI_SHELL_H */
