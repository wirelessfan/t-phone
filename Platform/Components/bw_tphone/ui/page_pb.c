/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_pb.c
Description : Phonebook List & Add/Edit screens (with 9-key SPIM IME).
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_ime.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_pb_service.h"
#include "bw_call_service.h"
#include <stdio.h>
#include <string.h>

#define PB_VISIBLE_ROWS 5u

/* --- PB List state --- */
static lv_obj_t *s_list_hdr;
static lv_obj_t *s_rows[PB_VISIBLE_ROWS];
static lv_obj_t *s_row_names[PB_VISIBLE_ROWS];
static lv_obj_t *s_row_nums[PB_VISIBLE_ROWS];
static uint32_t  s_sel_idx = 0u;
static uint32_t  s_top_idx = 0u;

/* --- PB Edit state --- */
typedef struct {
    uint32_t edit_id;
    char     prefill_num[24];
} pb_edit_arg_t;

static pb_edit_arg_t s_edit_arg;
static lv_obj_t     *s_ta_name;
static lv_obj_t     *s_ta_num;
static tphone_ime_t *s_pb_ime;
static uint8_t       s_focus_field = 0u; /* 0 = Name, 1 = Number */
static uint8_t       s_speed_slot  = 0u;
static lv_obj_t     *s_lbl_spd;

static void prvListRefresh(void)
{
    uint32_t cnt = bw_pb_count();
    char hdr[40];

    if (s_list_hdr == NULL) return;
    if (cnt == 0u) {
        s_sel_idx = 0u;
        s_top_idx = 0u;
    } else {
        if (s_sel_idx >= cnt) s_sel_idx = cnt - 1u;
        if (s_sel_idx < s_top_idx) s_top_idx = s_sel_idx;
        if (s_sel_idx >= s_top_idx + PB_VISIBLE_ROWS) {
            s_top_idx = s_sel_idx - PB_VISIBLE_ROWS + 1u;
        }
    }

    snprintf(hdr, sizeof(hdr), "\xe8\x81\x94\xe7\xb3\xbb\xe4\xba\xba (%lu/%u)", (unsigned long)cnt, (unsigned)BW_PB_MAX_ENTRIES); /* 联系人 */
    lv_label_set_text(s_list_hdr, hdr);

    for (uint32_t r = 0u; r < PB_VISIBLE_ROWS; r++) {
        uint32_t idx = s_top_idx + r;
        bw_pb_entry_t e;
        if (idx < cnt && bw_pb_get(idx, &e) == 0) {
            uint8_t sel = (idx == s_sel_idx);
            char nbuf[36];
            lv_obj_clear_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(s_rows[r], lv_color_hex(sel ? 0x2563EB : 0x1E293B), 0);
            lv_obj_set_style_border_color(s_rows[r], lv_color_hex(sel ? 0x60A5FA : 0x334155), 0);
            lv_label_set_text(s_row_names[r], e.name);
            if (e.speed_dial > 0u) {
                snprintf(nbuf, sizeof(nbuf), "%s [M%u]", e.number, (unsigned)e.speed_dial);
            } else {
                snprintf(nbuf, sizeof(nbuf), "%s", e.number);
            }
            lv_label_set_text(s_row_nums[r], nbuf);
        } else {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
        }
    }
    tphone_shell_set_softkeys("\xe6\x96\xb0\xe5\xbb\xba", cnt ? "\xe7\xbc\x96\xe8\xbe\x91" : "", "\xe8\xbf\x94\xe5\x9b\x9e"); /* 新建 | 编辑 | 返回 */
}

static void prvListOnLoad(lv_obj_t *root, const void *arg)
{
    (void)arg;
    s_list_hdr = lv_label_create(root);
    lv_obj_set_style_text_color(s_list_hdr, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(s_list_hdr, &bw_font_gb2312_16, 0);
    lv_obj_set_pos(s_list_hdr, 10, 6);

    for (uint32_t r = 0u; r < PB_VISIBLE_ROWS; r++) {
        lv_obj_t *row = lv_obj_create(root);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 224, 42);
        lv_obj_set_pos(row, 8, 28 + (lv_coord_t)(r * 46u));
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 6, 0);
        lv_obj_set_style_border_width(row, 1, 0);

        s_row_names[r] = lv_label_create(row);
        lv_obj_set_width(s_row_names[r], 208);
        lv_label_set_long_mode(s_row_names[r], LV_LABEL_LONG_CLIP);
        lv_obj_set_style_text_color(s_row_names[r], lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(s_row_names[r], &bw_font_gb2312_16, 0);
        lv_obj_set_pos(s_row_names[r], 8, 3);

        s_row_nums[r] = lv_label_create(row);
        lv_obj_set_width(s_row_nums[r], 208);
        lv_obj_set_style_text_color(s_row_nums[r], lv_color_hex(0xCBD5E1), 0);
        lv_obj_set_style_text_font(s_row_nums[r], &lv_font_montserrat_12, 0);
        lv_obj_set_pos(s_row_nums[r], 8, 23);

        s_rows[r] = row;
    }
}

static void prvListOnAppear(void)
{
    prvListRefresh();
}

static void prvListOnUnload(void)
{
    s_list_hdr = NULL;
    for (uint32_t r = 0u; r < PB_VISIBLE_ROWS; r++) {
        s_rows[r] = s_row_names[r] = s_row_nums[r] = NULL;
    }
}

static void prvListOnKey(uint16_t keycode, uint8_t pressed)
{
    uint32_t cnt = bw_pb_count();
    bw_pb_entry_t e;
    if (pressed == 0u) return;

    switch (keycode) {
    case TPHONE_KEY_UP:
        if (cnt > 0u) {
            s_sel_idx = (s_sel_idx > 0u) ? (s_sel_idx - 1u) : (cnt - 1u);
            prvListRefresh();
        }
        break;
    case TPHONE_KEY_DOWN:
        if (cnt > 0u) {
            s_sel_idx = (s_sel_idx + 1u) % cnt;
            prvListRefresh();
        }
        break;
    case TPHONE_KEY_CALL:
        if (cnt > 0u && bw_pb_get(s_sel_idx, &e) == 0) {
            bw_call_dial(e.number, 0u);
        }
        break;
    case TPHONE_KEY_OK:
        if (cnt > 0u && bw_pb_get(s_sel_idx, &e) == 0) {
            pb_edit_arg_t arg;
            memset(&arg, 0, sizeof(arg));
            arg.edit_id = e.id;
            (void)tphone_pm_push(TPHONE_PAGE_PB_EDIT, &arg);
        }
        break;
    case TPHONE_KEY_LSK:
        (void)tphone_pm_push(TPHONE_PAGE_PB_EDIT, NULL);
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
    if (ev->id == TPHONE_EVT_PB_CHANGED) {
        prvListRefresh();
    }
}

/* --- PB Edit implementation --- */
static void prvEditUpdateFocus(void)
{
    char sbuf[24];
    if (s_ta_name == NULL || s_ta_num == NULL) return;

    lv_obj_set_style_border_color(s_ta_name,
                                  lv_color_hex(s_focus_field == 0u ? 0x3B82F6 : 0x475569), 0);
    lv_obj_set_style_border_color(s_ta_num,
                                  lv_color_hex(s_focus_field == 1u ? 0x3B82F6 : 0x475569), 0);
    if (s_focus_field == 0u) {
        lv_obj_add_state(s_ta_name, LV_STATE_FOCUSED);
        lv_obj_clear_state(s_ta_num, LV_STATE_FOCUSED);
        tphone_ime_set_target(s_pb_ime, s_ta_name, TPHONE_IME_MODE_PY9K);
    } else {
        lv_obj_add_state(s_ta_num, LV_STATE_FOCUSED);
        lv_obj_clear_state(s_ta_name, LV_STATE_FOCUSED);
        tphone_ime_set_target(s_pb_ime, s_ta_num, TPHONE_IME_MODE_NUM);
    }
    if (s_speed_slot > 0u) {
        snprintf(sbuf, sizeof(sbuf), "\xe5\xbf\xab\xe6\x8d\xb7\xe6\x8b\xa8\xe5\x8f\xb7: M%u", (unsigned)s_speed_slot); /* 快捷拨号: M%u */
    } else {
        snprintf(sbuf, sizeof(sbuf), "\xe5\xbf\xab\xe6\x8d\xb7\xe6\x8b\xa8\xe5\x8f\xb7: \xe6\x97\xa0"); /* 快捷拨号: 无 */
    }
    lv_label_set_text(s_lbl_spd, sbuf);
}

static void prvEditOnLoad(lv_obj_t *root, const void *arg)
{
    lv_obj_t *hdr;
    lv_obj_t *l1;
    lv_obj_t *l2;
    bw_pb_entry_t existing;

    memset(&s_edit_arg, 0, sizeof(s_edit_arg));
    s_speed_slot  = 0u;
    s_focus_field = 0u;

    if (arg != NULL) {
        /* Can be pb_edit_arg_t* or a plain number string from dialer */
        const char *as_str = (const char *)arg;
        if (as_str[0] >= '0' && as_str[0] <= '9') {
            strncpy(s_edit_arg.prefill_num, as_str, sizeof(s_edit_arg.prefill_num) - 1u);
        } else {
            s_edit_arg = *(const pb_edit_arg_t *)arg;
        }
    }

    hdr = lv_label_create(root);
    lv_label_set_text(hdr, (s_edit_arg.edit_id != 0u) ? "\xe7\xbc\x96\xe8\xbe\x91\xe8\x81\x94\xe7\xb3\xbb\xe4\xba\xba" : "\xe6\x96\xb0\xe5\xbb\xba\xe8\x81\x94\xe7\xb3\xbb\xe4\xba\xba"); /* 编辑联系人 / 新建联系人 */
    lv_obj_set_style_text_color(hdr, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_pos(hdr, 10, 6);

    l1 = lv_label_create(root);
    lv_label_set_text(l1, "\xe5\xa7\x93\xe5\x90\x8d:"); /* 姓名: */
    lv_obj_set_style_text_font(l1, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(l1, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_pos(l1, 10, 26);

    s_ta_name = lv_textarea_create(root);
    lv_obj_set_size(s_ta_name, 220, 36);
    lv_obj_set_pos(s_ta_name, 10, 44);
    lv_textarea_set_one_line(s_ta_name, true);
    lv_textarea_set_max_length(s_ta_name, 32);
    lv_obj_set_style_text_font(s_ta_name, &bw_font_gb2312_16, 0);
    lv_obj_set_style_bg_color(s_ta_name, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_color(s_ta_name, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_border_width(s_ta_name, 2, 0);

    l2 = lv_label_create(root);
    lv_label_set_text(l2, "\xe5\x8f\xb7\xe7\xa0\x81:"); /* 号码: */
    lv_obj_set_style_text_font(l2, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(l2, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_pos(l2, 10, 84);

    s_ta_num = lv_textarea_create(root);
    lv_obj_set_size(s_ta_num, 220, 36);
    lv_obj_set_pos(s_ta_num, 10, 102);
    lv_textarea_set_one_line(s_ta_num, true);
    lv_textarea_set_max_length(s_ta_num, 20);
    lv_obj_set_style_text_font(s_ta_num, &lv_font_montserrat_16, 0);
    lv_obj_set_style_bg_color(s_ta_num, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_color(s_ta_num, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_border_width(s_ta_num, 2, 0);

    s_lbl_spd = lv_label_create(root);
    lv_obj_set_pos(s_lbl_spd, 10, 144);
    lv_obj_set_style_text_font(s_lbl_spd, &bw_font_gb2312_16, 0);
    lv_obj_set_style_text_color(s_lbl_spd, lv_color_hex(0xFACC15), 0);

    if (s_edit_arg.edit_id != 0u && bw_pb_get_by_id(s_edit_arg.edit_id, &existing) == 0) {
        lv_textarea_set_text(s_ta_name, existing.name);
        lv_textarea_set_text(s_ta_num, existing.number);
        s_speed_slot = existing.speed_dial;
    } else if (s_edit_arg.prefill_num[0] != '\0') {
        lv_textarea_set_text(s_ta_num, s_edit_arg.prefill_num);
    }

    s_pb_ime = tphone_ime_create(root, s_ta_name, TPHONE_IME_MODE_PY9K);
    prvEditUpdateFocus();
}

static void prvEditOnAppear(void)
{
    tphone_shell_set_softkeys("\xe4\xbf\x9d\xe5\xad\x98", "\xe7\xa1\xae\xe8\xae\xa4", "\xe9\x80\x80\xe6\xa0\xbc"); /* 保存 | 确认 | 退格 */
}

static void prvEditOnUnload(void)
{
    tphone_ime_destroy(s_pb_ime);
    s_pb_ime  = NULL;
    s_ta_name = NULL;
    s_ta_num  = NULL;
    s_lbl_spd = NULL;
}

static void prvEditOnKey(uint16_t keycode, uint8_t pressed)
{
    if (pressed == 0u) return;

    if (tphone_ime_handle_key(s_pb_ime, keycode, pressed)) {
        return;
    }

    switch (keycode) {
    case TPHONE_KEY_UP:
    case TPHONE_KEY_DOWN:
        s_focus_field = (uint8_t)(s_focus_field == 0u);
        prvEditUpdateFocus();
        break;
    case TPHONE_KEY_LSK: {
        const char *nm  = lv_textarea_get_text(s_ta_name);
        const char *num = lv_textarea_get_text(s_ta_num);
        if (num != NULL && num[0] != '\0') {
            if (s_edit_arg.edit_id != 0u) {
                (void)bw_pb_update(s_edit_arg.edit_id, nm, num, s_speed_slot);
            } else {
                (void)bw_pb_add(nm, num, s_speed_slot);
            }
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

static const tphone_page_ops_t s_pb_list_ops = {
    .name      = "PB_LIST",
    .on_load   = prvListOnLoad,
    .on_appear = prvListOnAppear,
    .on_unload = prvListOnUnload,
    .on_key    = prvListOnKey,
    .on_event  = prvListOnEvent,
};

static const tphone_page_ops_t s_pb_edit_ops = {
    .name      = "PB_EDIT",
    .on_load   = prvEditOnLoad,
    .on_appear = prvEditOnAppear,
    .on_unload = prvEditOnUnload,
    .on_key    = prvEditOnKey,
};

void tphone_page_pb_register(void)
{
    tphone_pm_register(TPHONE_PAGE_PB_LIST, &s_pb_list_ops);
    tphone_pm_register(TPHONE_PAGE_PB_EDIT, &s_pb_edit_ops);
}
