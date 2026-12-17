/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_sms.c
Description : SMS Inbox/Outbox List, Viewer & Compose (with 9-key SPIM IME).
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_ime.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_sms_service.h"
#include "bw_pb_service.h"
#include "bw_call_service.h"
#include <stdio.h>
#include <string.h>

#define SMS_VISIBLE_ROWS 5u

/* --- SMS List --- */
static lv_obj_t    *s_lbl_tab;
static lv_obj_t    *s_lbl_empty;
static lv_obj_t    *s_rows[SMS_VISIBLE_ROWS];
static lv_obj_t    *s_row_top[SMS_VISIBLE_ROWS];
static lv_obj_t    *s_row_sub[SMS_VISIBLE_ROWS];
static bw_sms_box_t s_box = BW_SMS_BOX_INBOX;
static uint32_t     s_sel = 0u;
static uint32_t     s_top = 0u;

/* --- SMS View --- */
typedef struct {
    bw_sms_box_t box;
    uint32_t     id;
} sms_view_arg_t;

static sms_view_arg_t s_view_arg;
static bw_sms_record_t s_view_rec;
static lv_obj_t      *s_lbl_view_peer;
static lv_obj_t      *s_lbl_view_meta;
static lv_obj_t      *s_lbl_view_body;

/* --- SMS Compose --- */
static char          s_compose_to_init[24];
static lv_obj_t     *s_ta_to;
static lv_obj_t     *s_ta_body;
static tphone_ime_t *s_sms_ime;
static uint8_t       s_compose_field = 0u; /* 0 = To, 1 = Body */

static void prvListRefresh(void)
{
    uint32_t cnt = bw_sms_count(s_box);
    char hdr[48];

    if (s_lbl_tab == NULL) return;
    snprintf(hdr, sizeof(hdr), "%s (%lu)  |  \xe5\xb7\xa6/\xe5\x8f\xb3\xe5\x88\x87\xe6\x8d\xa2",
             (s_box == BW_SMS_BOX_INBOX) ? "\xe6\x94\xb6\xe4\xbb\xb6\xe7\xae\xb1" : "\xe5\x8f\x91\xe4\xbb\xb6\xe7\xae\xb1", /* 收件箱 | 发件箱 */
             (unsigned long)cnt);
    lv_label_set_text(s_lbl_tab, hdr);

    if (cnt == 0u) {
        s_sel = s_top = 0u;
        lv_obj_clear_flag(s_lbl_empty, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_lbl_empty, LV_OBJ_FLAG_HIDDEN);
        if (s_sel >= cnt) s_sel = cnt - 1u;
        if (s_sel < s_top) s_top = s_sel;
        if (s_sel >= s_top + SMS_VISIBLE_ROWS) s_top = s_sel - SMS_VISIBLE_ROWS + 1u;
    }

    for (uint32_t r = 0u; r < SMS_VISIBLE_ROWS; r++) {
        uint32_t idx = s_top + r;
        bw_sms_record_t rec;
        if (idx < cnt && bw_sms_get(s_box, idx, &rec) == 0) {
            uint8_t sel = (idx == s_sel);
            bw_pb_entry_t pb;
            char top_txt[48];
            lv_obj_clear_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(s_rows[r], lv_color_hex(sel ? 0x2563EB : 0x1E293B), 0);
            lv_obj_set_style_border_color(s_rows[r], lv_color_hex(sel ? 0x60A5FA : 0x334155), 0);

            if (bw_pb_find_by_number(rec.peer, &pb) == 0) {
                snprintf(top_txt, sizeof(top_txt), "%s%s",
                         (rec.read_flag == 0u) ? "* " : "", pb.name);
            } else {
                snprintf(top_txt, sizeof(top_txt), "%s%s",
                         (rec.read_flag == 0u) ? "* " : "", rec.peer);
            }
            lv_label_set_text(s_row_top[r], top_txt);
            lv_label_set_text(s_row_sub[r], rec.text);
        } else {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
        }
    }
    tphone_shell_set_softkeys("\xe5\x86\x99\xe7\x9f\xad\xe4\xbf\xa1", cnt ? "\xe6\x9f\xa5\xe7\x9c\x8b" : "", "\xe8\xbf\x94\xe5\x9b\x9e"); /* 写短信 | 查看 | 返回 */
}

static void prvListOnLoad(lv_obj_t *root, const void *arg)
{
    (void)arg;
    s_lbl_tab = lv_label_create(root);
    lv_obj_set_style_text_color(s_lbl_tab, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(s_lbl_tab, &bw_font_gb2312_16, 0);
    lv_obj_set_pos(s_lbl_tab, 10, 6);

    s_lbl_empty = lv_label_create(root);
    lv_label_set_text(s_lbl_empty, "\xe6\x9a\x82\xe6\x97\xa0\xe7\x9f\xad\xe4\xbf\xa1"); /* 暂无短信 */
    lv_obj_set_style_text_color(s_lbl_empty, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(s_lbl_empty, LV_ALIGN_CENTER, 0, 0);

    for (uint32_t r = 0u; r < SMS_VISIBLE_ROWS; r++) {
        lv_obj_t *row = lv_obj_create(root);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 224, 42);
        lv_obj_set_pos(row, 8, 28 + (lv_coord_t)(r * 46u));
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 6, 0);
        lv_obj_set_style_border_width(row, 1, 0);

        s_row_top[r] = lv_label_create(row);
        lv_obj_set_width(s_row_top[r], 208);
        lv_label_set_long_mode(s_row_top[r], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_color(s_row_top[r], lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(s_row_top[r], &bw_font_gb2312_16, 0);
        lv_obj_set_pos(s_row_top[r], 8, 2);

        s_row_sub[r] = lv_label_create(row);
        lv_obj_set_width(s_row_sub[r], 208);
        lv_label_set_long_mode(s_row_sub[r], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_color(s_row_sub[r], lv_color_hex(0xCBD5E1), 0);
        lv_obj_set_style_text_font(s_row_sub[r], &bw_font_gb2312_16, 0);
        lv_obj_set_pos(s_row_sub[r], 8, 22);

        s_rows[r] = row;
    }
}

static void prvListOnAppear(void)
{
    prvListRefresh();
}

static void prvListOnUnload(void)
{
    s_lbl_tab   = NULL;
    s_lbl_empty = NULL;
    for (uint32_t r = 0u; r < SMS_VISIBLE_ROWS; r++) {
        s_rows[r] = s_row_top[r] = s_row_sub[r] = NULL;
    }
}

static void prvListOnKey(uint16_t keycode, uint8_t pressed)
{
    uint32_t cnt = bw_sms_count(s_box);
    bw_sms_record_t rec;
    if (pressed == 0u) return;

    switch (keycode) {
    case TPHONE_KEY_LEFT:
    case TPHONE_KEY_RIGHT:
        s_box = (s_box == BW_SMS_BOX_INBOX) ? BW_SMS_BOX_OUTBOX : BW_SMS_BOX_INBOX;
        s_sel = s_top = 0u;
        prvListRefresh();
        break;
    case TPHONE_KEY_UP:
        if (cnt > 0u) {
            s_sel = (s_sel > 0u) ? (s_sel - 1u) : (cnt - 1u);
            prvListRefresh();
        }
        break;
    case TPHONE_KEY_DOWN:
        if (cnt > 0u) {
            s_sel = (s_sel + 1u) % cnt;
            prvListRefresh();
        }
        break;
    case TPHONE_KEY_OK:
        if (cnt > 0u && bw_sms_get(s_box, s_sel, &rec) == 0) {
            sms_view_arg_t va;
            va.box = s_box;
            va.id  = rec.id;
            (void)tphone_pm_push(TPHONE_PAGE_SMS_VIEW, &va);
        }
        break;
    case TPHONE_KEY_LSK:
        (void)tphone_pm_push(TPHONE_PAGE_SMS_COMPOSE, NULL);
        break;
    case TPHONE_KEY_RSK:
    case TPHONE_KEY_BACK:
        (void)tphone_pm_pop();
        break;
    default:
        break;
    }
}

static void prvListOnEvent(const tphone_event_t *ev)
{
    if (ev->id == TPHONE_EVT_SMS_CHANGED || ev->id == TPHONE_EVT_SMS_RX) {
        prvListRefresh();
    }
}

/* --- SMS View --- */
static void prvViewOnLoad(lv_obj_t *root, const void *arg)
{
    lv_obj_t *card;
    bw_pb_entry_t pb;
    char peer_txt[80];
    char meta_txt[48];

    memset(&s_view_rec, 0, sizeof(s_view_rec));
    if (arg != NULL) {
        s_view_arg = *(const sms_view_arg_t *)arg;
        if (bw_sms_get_by_id(s_view_arg.box, s_view_arg.id, &s_view_rec) == 0 &&
            s_view_arg.box == BW_SMS_BOX_INBOX) {
            bw_sms_mark_read(s_view_rec.id);
        }
    }

    s_lbl_view_peer = lv_label_create(root);
    lv_obj_set_width(s_lbl_view_peer, 224);
    lv_obj_set_pos(s_lbl_view_peer, 10, 6);
    lv_obj_set_style_text_color(s_lbl_view_peer, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(s_lbl_view_peer, &bw_font_gb2312_16, 0);

    s_lbl_view_meta = lv_label_create(root);
    lv_obj_set_pos(s_lbl_view_meta, 10, 28);
    lv_obj_set_style_text_color(s_lbl_view_meta, lv_color_hex(0x94A3B8), 0);
    lv_obj_set_style_text_font(s_lbl_view_meta, &bw_font_gb2312_16, 0);

    card = lv_obj_create(root);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, 224, 206);
    lv_obj_set_pos(card, 8, 50);
    lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 8, 0);

    s_lbl_view_body = lv_label_create(card);
    lv_obj_set_width(s_lbl_view_body, 208);
    lv_label_set_long_mode(s_lbl_view_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_lbl_view_body, 8, 10);
    lv_obj_set_style_text_color(s_lbl_view_body, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_text_font(s_lbl_view_body, &bw_font_gb2312_16, 0);

    if (bw_pb_find_by_number(s_view_rec.peer, &pb) == 0) {
        snprintf(peer_txt, sizeof(peer_txt), "%s (%s)", pb.name, s_view_rec.peer);
    } else {
        snprintf(peer_txt, sizeof(peer_txt), "%s", s_view_rec.peer);
    }
    snprintf(meta_txt, sizeof(meta_txt), "%s | %s",
             (s_view_arg.box == BW_SMS_BOX_INBOX) ? "\xe6\x94\xb6\xe4\xbb\xb6\xe7\xae\xb1" : "\xe5\x8f\x91\xe4\xbb\xb6\xe7\xae\xb1",
             s_view_rec.encoding ? "UCS-2" : "GSM-7");
    lv_label_set_text(s_lbl_view_peer, peer_txt);
    lv_label_set_text(s_lbl_view_meta, meta_txt);
    lv_label_set_text(s_lbl_view_body, s_view_rec.text);
}

static void prvViewOnAppear(void)
{
    tphone_shell_set_softkeys("\xe5\x9b\x9e\xe5\xa4\x8d", "\xe5\x91\xbc\xe5\x8f\xab", "\xe8\xbf\x94\xe5\x9b\x9e"); /* 回复 | 呼叫 | 返回 */
}

static void prvViewOnUnload(void)
{
    s_lbl_view_peer = s_lbl_view_meta = s_lbl_view_body = NULL;
}

static void prvViewOnKey(uint16_t keycode, uint8_t pressed)
{
    if (pressed == 0u) return;
    switch (keycode) {
    case TPHONE_KEY_LSK:
        (void)tphone_pm_push(TPHONE_PAGE_SMS_COMPOSE, s_view_rec.peer);
        break;
    case TPHONE_KEY_CALL:
    case TPHONE_KEY_OK:
        if (s_view_rec.peer[0] != '\0') {
            bw_call_dial(s_view_rec.peer, 0u);
        }
        break;
    case TPHONE_KEY_RSK:
    case TPHONE_KEY_BACK:
        (void)tphone_pm_pop();
        break;
    default:
        break;
    }
}

/* --- SMS Compose --- */
static void prvComposeUpdateFocus(void)
{
    if (s_ta_to == NULL || s_ta_body == NULL) return;
    lv_obj_set_style_border_color(s_ta_to,
                                  lv_color_hex(s_compose_field == 0u ? 0x3B82F6 : 0x475569), 0);
    lv_obj_set_style_border_color(s_ta_body,
                                  lv_color_hex(s_compose_field == 1u ? 0x3B82F6 : 0x475569), 0);
    if (s_compose_field == 0u) {
        lv_obj_add_state(s_ta_to, LV_STATE_FOCUSED);
        lv_obj_clear_state(s_ta_body, LV_STATE_FOCUSED);
        tphone_ime_set_target(s_sms_ime, s_ta_to, TPHONE_IME_MODE_NUM);
    } else {
        lv_obj_add_state(s_ta_body, LV_STATE_FOCUSED);
        lv_obj_clear_state(s_ta_to, LV_STATE_FOCUSED);
        tphone_ime_set_target(s_sms_ime, s_ta_body, TPHONE_IME_MODE_PY9K);
    }
}

static void prvComposeOnLoad(lv_obj_t *root, const void *arg)
{
    lv_obj_t *l1;
    lv_obj_t *l2;

    memset(s_compose_to_init, 0, sizeof(s_compose_to_init));
    if (arg != NULL) {
        strncpy(s_compose_to_init, (const char *)arg, sizeof(s_compose_to_init) - 1u);
    }
    s_compose_field = (s_compose_to_init[0] != '\0') ? 1u : 0u;

    l1 = lv_label_create(root);
    lv_label_set_text(l1, "\xe6\x94\xb6\xe4\xbb\xb6\xe4\xba\xba:"); /* 收件人: */
    lv_obj_set_style_text_font(l1, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(l1, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_pos(l1, 10, 4);

    s_ta_to = lv_textarea_create(root);
    lv_obj_set_size(s_ta_to, 220, 34);
    lv_obj_set_pos(s_ta_to, 10, 22);
    lv_textarea_set_one_line(s_ta_to, true);
    lv_textarea_set_max_length(s_ta_to, 20);
    lv_obj_set_style_text_font(s_ta_to, &lv_font_montserrat_16, 0);
    lv_obj_set_style_bg_color(s_ta_to, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_color(s_ta_to, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_border_width(s_ta_to, 2, 0);
    if (s_compose_to_init[0] != '\0') {
        lv_textarea_set_text(s_ta_to, s_compose_to_init);
    }

    l2 = lv_label_create(root);
    lv_label_set_text(l2, "\xe6\xad\xa3\xe6\x96\x87 (\xe4\xb8\x8a/\xe4\xb8\x8b\xe5\x88\x87\xe6\xa0\x8f, #\xe5\x88\x87\xe8\xbe\x93\xe5\x85\xa5\xe6\xb3\x95):"); /* 正文 (上/下切栏, #切输入法): */
    lv_obj_set_style_text_font(l2, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(l2, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_pos(l2, 10, 60);

    s_ta_body = lv_textarea_create(root);
    lv_obj_set_size(s_ta_body, 220, 120);
    lv_obj_set_pos(s_ta_body, 10, 78);
    lv_textarea_set_max_length(s_ta_body, 200);
    lv_obj_set_style_text_font(s_ta_body, &bw_font_gb2312_16, 0);
    lv_obj_set_style_bg_color(s_ta_body, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_color(s_ta_body, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_border_width(s_ta_body, 2, 0);

    s_sms_ime = tphone_ime_create(root, s_ta_body, TPHONE_IME_MODE_PY9K);
    prvComposeUpdateFocus();
}

static void prvComposeOnAppear(void)
{
    tphone_shell_set_softkeys("\xe5\x8f\x91\xe9\x80\x81", "\xe7\xa1\xae\xe8\xae\xa4", "\xe9\x80\x80\xe6\xa0\xbc"); /* 发送 | 确认 | 退格 */
}

static void prvComposeOnUnload(void)
{
    tphone_ime_destroy(s_sms_ime);
    s_sms_ime = NULL;
    s_ta_to   = NULL;
    s_ta_body = NULL;
}

static void prvComposeOnKey(uint16_t keycode, uint8_t pressed)
{
    if (pressed == 0u) return;

    if (tphone_ime_handle_key(s_sms_ime, keycode, pressed)) {
        return;
    }

    switch (keycode) {
    case TPHONE_KEY_UP:
    case TPHONE_KEY_DOWN:
        s_compose_field = (uint8_t)(s_compose_field == 0u);
        prvComposeUpdateFocus();
        break;
    case TPHONE_KEY_LSK: {
        const char *to   = lv_textarea_get_text(s_ta_to);
        const char *body = lv_textarea_get_text(s_ta_body);
        if (to != NULL && to[0] != '\0' && body != NULL && body[0] != '\0') {
            (void)bw_sms_send(to, body);
            (void)tphone_pm_pop();
        }
        break;
    }
    case TPHONE_KEY_RSK:
    case TPHONE_KEY_BACK:
        (void)tphone_pm_pop();
        break;
    default:
        break;
    }
}

static const tphone_page_ops_t s_sms_list_ops = {
    .name      = "SMS_LIST",
    .on_load   = prvListOnLoad,
    .on_appear = prvListOnAppear,
    .on_unload = prvListOnUnload,
    .on_key    = prvListOnKey,
    .on_event  = prvListOnEvent,
};

static const tphone_page_ops_t s_sms_view_ops = {
    .name      = "SMS_VIEW",
    .on_load   = prvViewOnLoad,
    .on_appear = prvViewOnAppear,
    .on_unload = prvViewOnUnload,
    .on_key    = prvViewOnKey,
};

static const tphone_page_ops_t s_sms_compose_ops = {
    .name      = "SMS_COMPOSE",
    .on_load   = prvComposeOnLoad,
    .on_appear = prvComposeOnAppear,
    .on_unload = prvComposeOnUnload,
    .on_key    = prvComposeOnKey,
};

void tphone_page_sms_register(void)
{
    tphone_pm_register(TPHONE_PAGE_SMS_LIST, &s_sms_list_ops);
    tphone_pm_register(TPHONE_PAGE_SMS_VIEW, &s_sms_view_ops);
    tphone_pm_register(TPHONE_PAGE_SMS_COMPOSE, &s_sms_compose_ops);
}
