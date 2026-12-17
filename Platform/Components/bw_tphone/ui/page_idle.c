/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_idle.c
Description : Product-accurate OLED Black Idle / Home screen for U560 T-Phone.
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_pb_service.h"
#include "bw_cl_service.h"
#include "bw_sms_service.h"
#include "bw_call_service.h"
#include "bw_modem_if.h"
#include <stdio.h>

static lv_obj_t *s_lbl_time;
static lv_obj_t *s_lbl_carrier;
static lv_obj_t *s_lbl_date;
static lv_obj_t *s_pill_notify;
static lv_obj_t *s_lbl_notify;
static lv_obj_t *s_lbl_hint;
static uint32_t  s_uptime = 0u;

static void prvRefresh(void)
{
    uint32_t base_mins = 19u * 60u + 30u + (s_uptime / 60u);
    uint32_t hh = (base_mins / 60u) % 24u;
    uint32_t mm = base_mins % 60u;
    uint32_t unread = bw_sms_unread_count();
    uint32_t missed = bw_cl_unread_missed_count();
    const bw_call_ctx_t *ctx = bw_call_get_ctx();
    bw_modem_status_t mdm;
    char buf[64];

    bw_modem_get_status(&mdm);
    if (mdm.rtc_valid != 0u) {
        hh = mdm.rtc_hour;
        mm = mdm.rtc_min;
    }

    if (s_lbl_time != NULL) {
        snprintf(buf, sizeof(buf), "%02lu:%02lu", (unsigned long)hh, (unsigned long)mm);
        lv_label_set_text(s_lbl_time, buf);
    }
    if (s_lbl_carrier != NULL) {
        const char *op = mdm.operator_name[0] ? mdm.operator_name : "\xe4\xb8\xad\xe5\x9b\xbd\xe7\xa7\xbb\xe5\x8a\xa8";
        if (ctx->offhook) {
            snprintf(buf, sizeof(buf), "%s  (\xe5\xb7\xb2\xe6\x91\x98\xe6\x9c\xba)", op);
        } else {
            snprintf(buf, sizeof(buf), "%s", op);
        }
        lv_label_set_text(s_lbl_carrier, buf);
    }
    if (s_lbl_date != NULL && mdm.rtc_valid != 0u) {
        snprintf(buf, sizeof(buf), "%04u\xe5\xb9\xb4%02u\xe6\x9c\x88%02u\xe6\x97\xa5",
                 (unsigned)mdm.rtc_year, (unsigned)mdm.rtc_mon, (unsigned)mdm.rtc_day);
        lv_label_set_text(s_lbl_date, buf);
    }
    if (s_pill_notify != NULL && s_lbl_notify != NULL) {
        if (unread > 0u || missed > 0u) {
            snprintf(buf, sizeof(buf), "\xe6\x9c\xaa\xe8\xaf\xbb\xe7\x9f\xad\xe4\xbf\xa1:%lu   \xe6\x9c\xaa\xe6\x8e\xa5:%lu",
                     (unsigned long)unread, (unsigned long)missed); /* 未读短信:   未接: */
            lv_label_set_text(s_lbl_notify, buf);
            lv_obj_clear_flag(s_pill_notify, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_pill_notify, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void prvOnLoad(lv_obj_t *root, const void *arg)
{
    (void)arg;

    lv_obj_set_style_bg_color(root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

    s_lbl_time = lv_label_create(root);
    lv_obj_set_style_text_font(s_lbl_time, &lv_font_montserrat_40, 0);
    lv_obj_set_style_text_color(s_lbl_time, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(s_lbl_time, LV_ALIGN_TOP_MID, 0, 42);

    s_lbl_carrier = lv_label_create(root);
    lv_obj_set_style_text_font(s_lbl_carrier, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(s_lbl_carrier, lv_color_hex(0xE2E8F0), 0);
    lv_obj_align(s_lbl_carrier, LV_ALIGN_TOP_MID, 0, 96);

    s_lbl_date = lv_label_create(root);
    lv_obj_set_style_text_font(s_lbl_date, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(s_lbl_date, lv_color_hex(0x94A3B8), 0);
    lv_label_set_text(s_lbl_date, "2026\xe5\xb9\xb4" "12\xe6\x9c\x88" "17\xe6\x97\xa5"); /* 2026年12月17日 */
    lv_obj_align(s_lbl_date, LV_ALIGN_TOP_MID, 0, 120);

    s_pill_notify = lv_obj_create(root);
    lv_obj_remove_style_all(s_pill_notify);
    lv_obj_set_size(s_pill_notify, 196, 28);
    lv_obj_align(s_pill_notify, LV_ALIGN_TOP_MID, 0, 162);
    lv_obj_set_style_bg_color(s_pill_notify, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_bg_opa(s_pill_notify, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_pill_notify, 14, 0);
    lv_obj_set_style_border_width(s_pill_notify, 1, 0);
    lv_obj_set_style_border_color(s_pill_notify, lv_color_hex(0x334155), 0);

    s_lbl_notify = lv_label_create(s_pill_notify);
    lv_obj_set_style_text_font(s_lbl_notify, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(s_lbl_notify, lv_color_hex(0xFACC15), 0);
    lv_obj_center(s_lbl_notify);

    s_lbl_hint = lv_label_create(root);
    lv_obj_set_width(s_lbl_hint, 224);
    lv_obj_set_style_text_align(s_lbl_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_hint, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(s_lbl_hint, lv_color_hex(0x64748B), 0);
    lv_label_set_text(s_lbl_hint, "\xe6\x8c\x89" "0-9\xe6\x8b\xa8\xe5\x8f\xb7  \xe4\xb8\x8a/\xe4\xb8\x8b\xe7\x9c\x8b\xe7\x9f\xad\xe4\xbf\xa1"); /* 按0-9拨号  上/下看短信 */
    lv_obj_align(s_lbl_hint, LV_ALIGN_BOTTOM_MID, 0, -14);
}

static void prvOnAppear(void)
{
    tphone_shell_set_softkeys("\xe8\x8f\x9c\xe5\x8d\x95", "\xe7\xa1\xae\xe8\xae\xa4", "\xe8\x81\x94\xe7\xb3\xbb\xe4\xba\xba"); /* 菜单 | 确认 | 联系人 */
    prvRefresh();
}

static void prvOnUnload(void)
{
    s_lbl_time    = NULL;
    s_lbl_carrier = NULL;
    s_lbl_date    = NULL;
    s_pill_notify = NULL;
    s_lbl_notify  = NULL;
    s_lbl_hint    = NULL;
}

static void prvOnKey(uint16_t keycode, uint8_t pressed)
{
    if (pressed == 0u) return;

    if ((keycode >= TPHONE_KEY_0 && keycode <= TPHONE_KEY_9) ||
        keycode == TPHONE_KEY_STAR || keycode == TPHONE_KEY_HASH) {
        char init_ch[2] = {(char)keycode, '\0'};
        (void)tphone_pm_push(TPHONE_PAGE_DIALER, init_ch);
        return;
    }

    switch (keycode) {
    case TPHONE_KEY_LSK:
    case TPHONE_KEY_OK:
        (void)tphone_pm_push(TPHONE_PAGE_MENU, NULL);
        break;
    case TPHONE_KEY_RSK:
        (void)tphone_pm_push(TPHONE_PAGE_PB_LIST, NULL);
        break;
    case TPHONE_KEY_CALL:
        (void)tphone_pm_push(TPHONE_PAGE_CL_LIST, NULL);
        break;
    case TPHONE_KEY_UP:
    case TPHONE_KEY_DOWN:
        (void)tphone_pm_push(TPHONE_PAGE_SMS_LIST, NULL);
        break;
    case TPHONE_KEY_HANDSFREE:
        bw_call_toggle_hf();
        break;
    default:
        break;
    }
}

static void prvOnEvent(const tphone_event_t *ev)
{
    if (ev->id == TPHONE_EVT_TICK_1S) {
        s_uptime = ev->u32;
        prvRefresh();
    } else if (ev->id == TPHONE_EVT_SMS_RX) {
        if (s_pill_notify != NULL && s_lbl_notify != NULL) {
            char msg[68];
            snprintf(msg, sizeof(msg), "\xe6\x96\xb0\xe7\x9f\xad\xe4\xbf\xa1: %s", ev->text); /* 新短信: */
            lv_label_set_text(s_lbl_notify, msg);
            lv_obj_clear_flag(s_pill_notify, LV_OBJ_FLAG_HIDDEN);
        }
    } else if (ev->id == TPHONE_EVT_PB_CHANGED || ev->id == TPHONE_EVT_CL_CHANGED ||
               ev->id == TPHONE_EVT_SMS_CHANGED || ev->id == TPHONE_EVT_SYS_CHANGED) {
        prvRefresh();
    }
}

static const tphone_page_ops_t s_idle_ops = {
    .name      = "IDLE",
    .on_load   = prvOnLoad,
    .on_appear = prvOnAppear,
    .on_unload = prvOnUnload,
    .on_key    = prvOnKey,
    .on_event  = prvOnEvent,
};

void tphone_page_idle_register(void)
{
    tphone_pm_register(TPHONE_PAGE_IDLE, &s_idle_ops);
}
