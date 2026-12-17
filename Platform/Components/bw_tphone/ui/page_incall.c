/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_incall.c
Description : Preempting Incoming / Outgoing / Active / SOS Call screen.
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_call_service.h"
#include "bw_modem_if.h"
#include <stdio.h>

static lv_obj_t *s_badge;
static lv_obj_t *s_lbl_badge;
static lv_obj_t *s_lbl_name;
static lv_obj_t *s_lbl_num;
static lv_obj_t *s_lbl_timer;
static lv_obj_t *s_lbl_voice;
static lv_obj_t *s_lbl_flags;

static void prvRefresh(void)
{
    const bw_call_ctx_t *ctx = bw_call_get_ctx();
    uint32_t bg = 0x16A34A;
    const char *st_txt = "\xe9\x80\x9a\xe8\xaf\x9d\xe4\xb8\xad"; /* 通话中 */
    char buf[64];

    if (s_badge == NULL) return;

    switch (ctx->state) {
    case TPHONE_STATE_INCOMING:
        bg     = 0xD97706;
        st_txt = "\xe6\x9d\xa5\xe7\x94\xb5\xe5\x93\x8d\xe9\x93\x83"; /* 来电响铃 */
        tphone_shell_set_softkeys("\xe6\x8e\xa5\xe5\x90\xac", "\xe6\x8e\xa5\xe5\x90\xac", "\xe6\x8b\x92\xe6\x8e\xa5"); /* 接听 | 接听 | 拒接 */
        break;
    case TPHONE_STATE_CALLING:
        bg     = 0x2563EB;
        st_txt = "\xe6\xad\xa3\xe5\x9c\xa8\xe5\x91\xbc\xe5\x8f\xab..."; /* 正在呼叫... */
        tphone_shell_set_softkeys("\xe5\x85\x8d\xe6\x8f\x90", "", "\xe6\x8c\x82\xe6\x96\xad"); /* 免提 | "" | 挂断 */
        break;
    case TPHONE_STATE_SOS:
        bg     = 0xDC2626;
        st_txt = "\xe7\xb4\xa7\xe6\x80\xa5\xe5\x91\xbc\xe5\x8f\xab SOS"; /* 紧急呼叫 SOS */
        tphone_shell_set_softkeys("\xe5\x85\x8d\xe6\x8f\x90", "\xe9\x9d\x99\xe9\x9f\xb3", "\xe6\x8c\x82\xe6\x96\xad");
        break;
    default:
        bg     = 0x16A34A;
        st_txt = "\xe9\x80\x9a\xe8\xaf\x9d\xe4\xb8\xad"; /* 通话中 */
        tphone_shell_set_softkeys("\xe5\x85\x8d\xe6\x8f\x90", "\xe9\x9d\x99\xe9\x9f\xb3", "\xe6\x8c\x82\xe6\x96\xad");
        break;
    }

    lv_obj_set_style_bg_color(s_badge, lv_color_hex(bg), 0);
    lv_label_set_text(s_lbl_badge, st_txt);

    lv_label_set_text(s_lbl_name, ctx->peer_name[0] ? ctx->peer_name : "\xe6\x9c\xaa\xe7\x9f\xa5\xe5\x8f\xb7\xe7\xa0\x81"); /* 未知号码 */
    lv_label_set_text(s_lbl_num, ctx->peer_number[0] ? ctx->peer_number : "---");

    if (ctx->state == TPHONE_STATE_IN_CALL || ctx->state == TPHONE_STATE_SOS) {
        bw_modem_status_t mdm;
        bw_modem_get_status(&mdm);
        snprintf(buf, sizeof(buf), "%02lu:%02lu",
                 (unsigned long)(ctx->call_secs / 60u),
                 (unsigned long)(ctx->call_secs % 60u));
        if (s_lbl_voice != NULL) {
            char vbuf[48];
            if (ctx->dtmf_buf[0] != '\0') {
                snprintf(vbuf, sizeof(vbuf), "DTMF: %s", ctx->dtmf_buf);
            } else {
                snprintf(vbuf, sizeof(vbuf), "%s  UL:%lu DL:%lu",
                         mdm.codec ? "AMR-WB" : "AMR-NB",
                         (unsigned long)mdm.voice_ul_cnt,
                         (unsigned long)mdm.voice_dl_cnt);
            }
            lv_label_set_text(s_lbl_voice, vbuf);
            lv_obj_clear_flag(s_lbl_voice, LV_OBJ_FLAG_HIDDEN);
        }
    } else if (ctx->state == TPHONE_STATE_INCOMING) {
        snprintf(buf, sizeof(buf), "\xe6\x8c\xaf\xe9\x93\x83\xe4\xb8\xad..."); /* 振铃中... */
        if (s_lbl_voice != NULL) lv_obj_add_flag(s_lbl_voice, LV_OBJ_FLAG_HIDDEN);
    } else {
        snprintf(buf, sizeof(buf), "\xe6\x8e\xa5\xe9\x80\x9a\xe4\xb8\xad..."); /* 接通中... */
        if (s_lbl_voice != NULL) lv_obj_add_flag(s_lbl_voice, LV_OBJ_FLAG_HIDDEN);
    }
    lv_label_set_text(s_lbl_timer, buf);

    snprintf(buf, sizeof(buf), "\xe5\x85\x8d\xe6\x8f\x90:%s   \xe9\x9d\x99\xe9\x9f\xb3:%s   \xe9\x9f\xb3\xe9\x87\x8f:%u",
             ctx->handsfree ? "\xe5\xbc\x80" : "\xe5\x85\xb3",
             ctx->mute ? "\xe5\xbc\x80" : "\xe5\x85\xb3",
             (unsigned)ctx->vol);
    lv_label_set_text(s_lbl_flags, buf);
}

static void prvOnLoad(lv_obj_t *root, const void *arg)
{
    lv_obj_t *card;
    (void)arg;

    lv_obj_set_style_bg_color(root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

    card = lv_obj_create(root);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, 224, 236);
    lv_obj_align(card, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x334155), 0);
    lv_obj_set_style_radius(card, 12, 0);

    s_badge = lv_obj_create(card);
    lv_obj_remove_style_all(s_badge);
    lv_obj_set_size(s_badge, 196, 30);
    lv_obj_align(s_badge, LV_ALIGN_TOP_MID, 0, 14);
    lv_obj_set_style_bg_opa(s_badge, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_badge, 8, 0);

    s_lbl_badge = lv_label_create(s_badge);
    lv_obj_set_style_text_color(s_lbl_badge, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(s_lbl_badge, &bw_font_gb2312_16, 0);
    lv_obj_center(s_lbl_badge);

    s_lbl_name = lv_label_create(card);
    lv_obj_set_width(s_lbl_name, 204);
    lv_obj_set_style_text_align(s_lbl_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_lbl_name, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(s_lbl_name, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_name, LV_ALIGN_TOP_MID, 0, 56);

    s_lbl_num = lv_label_create(card);
    lv_obj_set_width(s_lbl_num, 204);
    lv_obj_set_style_text_align(s_lbl_num, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_lbl_num, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(s_lbl_num, &lv_font_montserrat_20, 0);
    lv_obj_align(s_lbl_num, LV_ALIGN_TOP_MID, 0, 82);

    s_lbl_timer = lv_label_create(card);
    lv_obj_set_style_text_color(s_lbl_timer, lv_color_hex(0x4ADE80), 0);
    lv_obj_set_style_text_font(s_lbl_timer, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_timer, LV_ALIGN_TOP_MID, 0, 120);

    s_lbl_voice = lv_label_create(card);
    lv_obj_set_width(s_lbl_voice, 210);
    lv_obj_set_style_text_align(s_lbl_voice, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_lbl_voice, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_text_font(s_lbl_voice, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_voice, LV_ALIGN_TOP_MID, 0, 150);

    s_lbl_flags = lv_label_create(card);
    lv_obj_set_style_text_color(s_lbl_flags, lv_color_hex(0x94A3B8), 0);
    lv_obj_set_style_text_font(s_lbl_flags, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_flags, LV_ALIGN_BOTTOM_MID, 0, -18);
}

static void prvOnAppear(void)
{
    prvRefresh();
}

static void prvOnUnload(void)
{
    s_badge = s_lbl_badge = s_lbl_name = s_lbl_num = s_lbl_timer = s_lbl_voice = s_lbl_flags = NULL;
}

static void prvOnKey(uint16_t keycode, uint8_t pressed)
{
    const bw_call_ctx_t *ctx = bw_call_get_ctx();
    if (pressed == 0u) return;

    if (ctx->state == TPHONE_STATE_INCOMING) {
        if (keycode == TPHONE_KEY_CALL || keycode == TPHONE_KEY_OK || keycode == TPHONE_KEY_LSK) {
            bw_call_answer();
            return;
        }
        if (keycode == TPHONE_KEY_RSK || keycode == TPHONE_KEY_BACK || keycode == TPHONE_KEY_HANGUP) {
            bw_call_hangup();
            return;
        }
    }

    if ((ctx->state == TPHONE_STATE_IN_CALL || ctx->state == TPHONE_STATE_SOS) &&
        ((keycode >= TPHONE_KEY_0 && keycode <= TPHONE_KEY_9) ||
         keycode == TPHONE_KEY_STAR || keycode == TPHONE_KEY_HASH)) {
        bw_call_send_dtmf((char)keycode);
        return;
    }

    switch (keycode) {
    case TPHONE_KEY_LSK:
    case TPHONE_KEY_HANDSFREE:
        bw_call_toggle_hf();
        break;
    case TPHONE_KEY_OK:
    case TPHONE_KEY_MUTE:
        bw_call_toggle_mute();
        break;
    case TPHONE_KEY_RSK:
    case TPHONE_KEY_HANGUP:
    case TPHONE_KEY_BACK:
        bw_call_hangup();
        break;
    default:
        break;
    }
}

static void prvOnEvent(const tphone_event_t *ev)
{
    if (ev->id == TPHONE_EVT_TICK_1S || ev->id == TPHONE_EVT_CALL_STATE ||
        ev->id == TPHONE_EVT_SYS_CHANGED) {
        prvRefresh();
    }
}

static const tphone_page_ops_t s_incall_ops = {
    .name      = "INCALL",
    .on_load   = prvOnLoad,
    .on_appear = prvOnAppear,
    .on_unload = prvOnUnload,
    .on_key    = prvOnKey,
    .on_event  = prvOnEvent,
};

void tphone_page_incall_register(void)
{
    tphone_pm_register(TPHONE_PAGE_INCALL, &s_incall_ops);
}
