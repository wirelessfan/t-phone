/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_ui_shell.c
Description : Top-level 240x320 UI shell, status bar, softkeys & preemption hook.
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_ime.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_pb_service.h"
#include "bw_cl_service.h"
#include "bw_sms_service.h"
#include "bw_call_service.h"
#include "bw_modem_if.h"
#include "basic_io.h"
#include <stdio.h>
#include <string.h>

static lv_obj_t *s_lbl_sig;
static lv_obj_t *s_lbl_badges;
static lv_obj_t *s_lbl_clock;
static lv_obj_t *s_lbl_lsk;
static lv_obj_t *s_lbl_mid;
static lv_obj_t *s_lbl_rsk;
static uint32_t  s_uptime_secs = 0u;
static char      s_last_sig[24];
static char      s_last_badges[40];
static char      s_last_clock[16];

void tphone_shell_set_softkeys(const char *lsk, const char *mid, const char *rsk)
{
    if (s_lbl_lsk != NULL) lv_label_set_text(s_lbl_lsk, lsk ? lsk : "");
    if (s_lbl_mid != NULL) lv_label_set_text(s_lbl_mid, mid ? mid : "");
    if (s_lbl_rsk != NULL) lv_label_set_text(s_lbl_rsk, rsk ? rsk : "");
}

void tphone_shell_refresh_statusbar(void)
{
    const bw_call_ctx_t *ctx = bw_call_get_ctx();
    bw_modem_status_t mdm;
    uint32_t unread_sms = bw_sms_unread_count();
    uint32_t missed_cl  = bw_cl_unread_missed_count();
    uint32_t hh = (s_uptime_secs / 3600u) % 24u;
    uint32_t mm = (s_uptime_secs / 60u) % 60u;
    uint32_t ss = s_uptime_secs % 60u;
    char sig_buf[24];
    char badge_buf[40];
    char clk_buf[16];

    bw_modem_get_status(&mdm);

    if (s_lbl_sig != NULL) {
        if (ctx->offhook) {
            snprintf(sig_buf, sizeof(sig_buf), "5G \xe6\x91\x98\xe6\x9c\xba"); /* 5G 摘机 */
        } else if (mdm.ims_reg != 0u) {
            snprintf(sig_buf, sizeof(sig_buf), "%s", (mdm.rat_act == 12u) ? "5G VoNR" : "4G VoLTE");
        } else {
            snprintf(sig_buf, sizeof(sig_buf), "5G VoLTE");
        }
        if (strcmp(s_last_sig, sig_buf) != 0) {
            snprintf(s_last_sig, sizeof(s_last_sig), "%s", sig_buf);
            lv_label_set_text(s_lbl_sig, sig_buf);
            lv_obj_set_style_text_color(s_lbl_sig,
                                        lv_color_hex(ctx->offhook ? 0xFBBF24 : 0xE2E8F0), 0);
        }
    }

    if (s_lbl_badges != NULL) {
        uint32_t badge_color;
        if (unread_sms > 0u || missed_cl > 0u) {
            snprintf(badge_buf, sizeof(badge_buf), "\xe7\x9f\xad:%lu \xe6\x9c\xaa:%lu",
                     (unsigned long)unread_sms, (unsigned long)missed_cl); /* 短: 未: */
            badge_color = 0xFACC15u;
        } else {
            snprintf(badge_buf, sizeof(badge_buf), "WiFi:%s", ctx->wifi_on ? "\xe5\xbc\x80" : "\xe5\x85\xb3"); /* 开 / 关 */
            badge_color = 0x93C5FDu;
        }
        if (strcmp(s_last_badges, badge_buf) != 0) {
            snprintf(s_last_badges, sizeof(s_last_badges), "%s", badge_buf);
            lv_obj_set_style_text_color(s_lbl_badges, lv_color_hex(badge_color), 0);
            lv_label_set_text(s_lbl_badges, badge_buf);
        }
    }

    if (s_lbl_clock != NULL) {
        (void)hh;
        (void)mm;
        (void)ss;
        snprintf(clk_buf, sizeof(clk_buf), "S%u [100%%]", (unsigned)mdm.signal_bars);
        if (strcmp(s_last_clock, clk_buf) != 0) {
            snprintf(s_last_clock, sizeof(s_last_clock), "%s", clk_buf);
            lv_label_set_text(s_lbl_clock, clk_buf);
            lv_obj_set_style_text_color(s_lbl_clock, lv_color_hex(0x4ADE80), 0);
        }
    }
}

static void prvEventSink(const tphone_event_t *ev)
{
    if (ev == NULL) {
        return;
    }

    if (ev->id == TPHONE_EVT_MODEM_IMS) {
        bw_modem_process_pending_ims();
    } else if (ev->id == TPHONE_EVT_INCOMING_CALL) {
        /* Modal preemption: interrupts ANY active screen while keeping stack intact */
        (void)tphone_pm_preempt_push(TPHONE_PAGE_INCALL, NULL);
    } else if (ev->id == TPHONE_EVT_CALL_STATE) {
        const bw_call_ctx_t *ctx = bw_call_get_ctx();
        if (ctx->state == TPHONE_STATE_IDLE) {
            if (tphone_pm_is_preempting() != 0) {
                (void)tphone_pm_preempt_pop();
            } else if (tphone_pm_current() == TPHONE_PAGE_INCALL) {
                (void)tphone_pm_pop();
            }
        } else if (tphone_pm_current() != TPHONE_PAGE_INCALL) {
            (void)tphone_pm_preempt_push(TPHONE_PAGE_INCALL, NULL);
        }
    }

    tphone_shell_refresh_statusbar();
    tphone_pm_dispatch_event(ev);
}

void tphone_ui_shell_init(void *lv_group)
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_t *hdr;
    lv_obj_t *viewport;
    lv_obj_t *ftr;

    (void)lv_group;

    bw_pb_init();
    bw_cl_init();
    bw_sms_init();
    bw_call_init();
    bw_modem_if_init();

    {
        char py_res[96], en_res[96];
        (void)tphone_ime_selftest_query("64", 0, py_res, sizeof(py_res));
        (void)tphone_ime_selftest_query("43556", 1, en_res, sizeof(en_res));
        io_printf("[tphone_ime] selftest py(64)=[%s] en(43556)=[%s]\r\n", py_res, en_res);
    }

    lv_obj_remove_style_all(scr);
    lv_obj_set_size(scr, 240, 320);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* Top Status Bar (26px, OLED Black matching product UI) */
    hdr = lv_obj_create(scr);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, 240, 26);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_style_bg_color(hdr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(hdr, lv_color_hex(0x1E293B), 0);

    s_lbl_sig = lv_label_create(hdr);
    lv_obj_set_style_text_font(s_lbl_sig, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_sig, LV_ALIGN_LEFT_MID, 6, 0);

    s_lbl_badges = lv_label_create(hdr);
    lv_obj_set_style_text_font(s_lbl_badges, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_badges, LV_ALIGN_CENTER, 8, 0);

    s_lbl_clock = lv_label_create(hdr);
    lv_obj_set_style_text_color(s_lbl_clock, lv_color_hex(0x4ADE80), 0);
    lv_obj_set_style_text_font(s_lbl_clock, &lv_font_montserrat_12, 0);
    lv_obj_align(s_lbl_clock, LV_ALIGN_RIGHT_MID, -6, 0);

    /* Viewport (266px) */
    viewport = lv_obj_create(scr);
    lv_obj_remove_style_all(viewport);
    lv_obj_set_size(viewport, 240, 266);
    lv_obj_set_pos(viewport, 0, 26);
    lv_obj_clear_flag(viewport, LV_OBJ_FLAG_SCROLLABLE);

    /* Softkey Bar (28px, OLED Black with crisp CJK softkey labels) */
    ftr = lv_obj_create(scr);
    lv_obj_remove_style_all(ftr);
    lv_obj_set_size(ftr, 240, 28);
    lv_obj_set_pos(ftr, 0, 292);
    lv_obj_set_style_bg_color(ftr, lv_color_hex(0x090D14), 0);
    lv_obj_set_style_bg_opa(ftr, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ftr, 1, 0);
    lv_obj_set_style_border_side(ftr, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(ftr, lv_color_hex(0x1E293B), 0);

    s_lbl_lsk = lv_label_create(ftr);
    lv_obj_set_style_text_color(s_lbl_lsk, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_text_font(s_lbl_lsk, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_lsk, LV_ALIGN_LEFT_MID, 10, 0);

    s_lbl_mid = lv_label_create(ftr);
    lv_obj_set_style_text_color(s_lbl_mid, lv_color_hex(0x60A5FA), 0);
    lv_obj_set_style_text_font(s_lbl_mid, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_mid, LV_ALIGN_CENTER, 0, 0);

    s_lbl_rsk = lv_label_create(ftr);
    lv_obj_set_style_text_color(s_lbl_rsk, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_text_font(s_lbl_rsk, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_rsk, LV_ALIGN_RIGHT_MID, -10, 0);

    tphone_eventbus_init(prvEventSink);
    tphone_pm_init(viewport);

    tphone_page_idle_register();
    tphone_page_dialer_register();
    tphone_page_incall_register();
    tphone_page_menu_register();
    tphone_page_pb_register();
    tphone_page_cl_register();
    tphone_page_sms_register();
    tphone_page_settings_register();

    tphone_shell_refresh_statusbar();
    (void)tphone_pm_push(TPHONE_PAGE_IDLE, NULL);
}

void tphone_ui_shell_on_key(uint16_t keycode, uint8_t pressed)
{
    const bw_call_ctx_t *ctx = bw_call_get_ctx();

    if (pressed == 0u) {
        return;
    }
    bw_call_set_last_key(keycode);

    /* Global hardware & simulator shortcuts */
    switch (keycode) {
    case TPHONE_KEY_VOL_UP:
        bw_call_vol_delta(1);
        return;
    case TPHONE_KEY_VOL_DN:
        bw_call_vol_delta(-1);
        return;
    case TPHONE_KEY_WIFI_ON:
        bw_call_set_wifi(1u);
        return;
    case TPHONE_KEY_WIFI_OFF:
        bw_call_set_wifi(0u);
        return;
    case TPHONE_KEY_HOOK:
        bw_call_toggle_hook();
        return;
    case TPHONE_KEY_SOS:
        bw_call_dial("110", 1u);
        return;
    case TPHONE_KEY_M1:
    case TPHONE_KEY_M2:
    case TPHONE_KEY_M3: {
        bw_pb_entry_t pb;
        uint8_t slot = (uint8_t)(keycode - TPHONE_KEY_M1 + 1u);
        const char *fallback[3] = {"13800138000", "13912345678", "120"};
        if (bw_pb_find_by_speed_dial(slot, &pb) == 0) {
            bw_call_dial(pb.number, 0u);
        } else {
            bw_call_dial(fallback[slot - 1u], 0u);
        }
        return;
    }
    case TPHONE_KEY_SIM_INCOMING:
        bw_call_inject_incoming("13800138000");
        return;
    case TPHONE_KEY_SIM_SMS_RX:
        (void)bw_sms_inject_rx("13912345678", "\xe5\x91\xa8\xe5\xb7\xa5: \xe4\xbd\xa0\xe5\xa5\xbd\xe4\xb8\x96\xe7\x95\x8c"); /* 周工: 你好世界 */
        return;
    case TPHONE_KEY_HANGUP:
        if (ctx->state != TPHONE_STATE_IDLE && ctx->state != TPHONE_STATE_DIALING) {
            bw_call_hangup();
            return;
        }
        break;
    default:
        break;
    }

    tphone_pm_handle_key(keycode, pressed);
}

void tphone_ui_shell_tick_1s(uint32_t uptime_secs)
{
    s_uptime_secs = uptime_secs;
    bw_modem_tick_1s();
    bw_call_tick_1s(uptime_secs);
    (void)tphone_eventbus_post(TPHONE_EVT_TICK_1S, uptime_secs, NULL);
}
