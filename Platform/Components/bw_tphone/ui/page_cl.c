/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_cl.c
Description : Call Log history screen (All/Missed/Dialed/Received + Redial).
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_cl_service.h"
#include "bw_call_service.h"
#include <stdio.h>

#define CL_VISIBLE_ROWS 5u

static const char *const s_tabs[4] = {
    "\xe5\x85\xa8\xe9\x83\xa8",     /* 全部 */
    "\xe6\x9c\xaa\xe6\x8e\xa5",     /* 未接 */
    "\xe5\xb7\xb2\xe6\x8b\xa8",     /* 已拨 */
    "\xe5\xb7\xb2\xe6\x8e\xa5"      /* 已接 */
};
static lv_obj_t    *s_lbl_tab;
static lv_obj_t    *s_lbl_empty;
static lv_obj_t    *s_rows[CL_VISIBLE_ROWS];
static lv_obj_t    *s_row_top[CL_VISIBLE_ROWS];
static lv_obj_t    *s_row_sub[CL_VISIBLE_ROWS];
static bw_cl_type_t s_filter = BW_CL_FILTER_ALL;
static uint32_t     s_sel    = 0u;
static uint32_t     s_top    = 0u;

static const char *prvTypeTag(uint8_t t)
{
    switch (t) {
    case BW_CL_MISSED:   return "[\xe6\x9c\xaa\xe6\x8e\xa5]"; /* [未接] */
    case BW_CL_DIALED:   return "[\xe5\xb7\xb2\xe6\x8b\xa8]"; /* [已拨] */
    case BW_CL_RECEIVED: return "[\xe5\xb7\xb2\xe6\x8e\xa5]"; /* [已接] */
    default:             return "[?]";
    }
}

static void prvRefresh(void)
{
    uint32_t cnt = bw_cl_count(s_filter);
    char hdr[48];

    if (s_lbl_tab == NULL) return;
    snprintf(hdr, sizeof(hdr), "\xe9\x80\x9a\xe8\xaf\x9d\xe8\xae\xb0\xe5\xbd\x95: <%s> (%lu)", s_tabs[s_filter], (unsigned long)cnt); /* 通话记录 */
    lv_label_set_text(s_lbl_tab, hdr);

    if (cnt == 0u) {
        s_sel = s_top = 0u;
        lv_obj_clear_flag(s_lbl_empty, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_lbl_empty, LV_OBJ_FLAG_HIDDEN);
        if (s_sel >= cnt) s_sel = cnt - 1u;
        if (s_sel < s_top) s_top = s_sel;
        if (s_sel >= s_top + CL_VISIBLE_ROWS) s_top = s_sel - CL_VISIBLE_ROWS + 1u;
    }

    for (uint32_t r = 0u; r < CL_VISIBLE_ROWS; r++) {
        uint32_t idx = s_top + r;
        bw_cl_entry_t e;
        if (idx < cnt && bw_cl_get(s_filter, idx, &e) == 0) {
            uint8_t sel = (idx == s_sel);
            char top_txt[64];
            char sub_txt[48];
            lv_obj_clear_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(s_rows[r], lv_color_hex(sel ? 0x2563EB : 0x1E293B), 0);
            lv_obj_set_style_border_color(s_rows[r], lv_color_hex(sel ? 0x60A5FA : 0x334155), 0);

            snprintf(top_txt, sizeof(top_txt), "%s %s",
                     prvTypeTag(e.type), e.name[0] ? e.name : e.number);
            snprintf(sub_txt, sizeof(sub_txt), "%s  (%lu\xe7\xa7\x92)", /* (%lu秒) */
                     e.number, (unsigned long)e.duration_s);
            lv_label_set_text(s_row_top[r], top_txt);
            lv_label_set_text(s_row_sub[r], sub_txt);
        } else {
            lv_obj_add_flag(s_rows[r], LV_OBJ_FLAG_HIDDEN);
        }
    }
    tphone_shell_set_softkeys(cnt ? "\xe6\xb8\x85\xe7\xa9\xba" : "",
                              cnt ? "\xe5\x91\xbc\xe5\x8f\xab" : "", "\xe8\xbf\x94\xe5\x9b\x9e"); /* 清空 | 呼叫 | 返回 */
}

static void prvOnLoad(lv_obj_t *root, const void *arg)
{
    (void)arg;
    s_lbl_tab = lv_label_create(root);
    lv_obj_set_style_text_color(s_lbl_tab, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(s_lbl_tab, &bw_font_gb2312_16, 0);
    lv_obj_set_pos(s_lbl_tab, 10, 6);

    s_lbl_empty = lv_label_create(root);
    lv_label_set_text(s_lbl_empty, "\xe6\x9a\x82\xe6\x97\xa0\xe9\x80\x9a\xe8\xaf\x9d\xe8\xae\xb0\xe5\xbd\x95"); /* 暂无通话记录 */
    lv_obj_set_style_text_color(s_lbl_empty, lv_color_hex(0x94A3B8), 0);
    lv_obj_align(s_lbl_empty, LV_ALIGN_CENTER, 0, 0);

    for (uint32_t r = 0u; r < CL_VISIBLE_ROWS; r++) {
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
        lv_obj_set_pos(s_row_top[r], 8, 3);

        s_row_sub[r] = lv_label_create(row);
        lv_obj_set_width(s_row_sub[r], 208);
        lv_obj_set_style_text_color(s_row_sub[r], lv_color_hex(0xCBD5E1), 0);
        lv_obj_set_style_text_font(s_row_sub[r], &bw_font_gb2312_16, 0);
        lv_obj_set_pos(s_row_sub[r], 8, 23);

        s_rows[r] = row;
    }
}

static void prvOnAppear(void)
{
    bw_cl_mark_all_seen();
    prvRefresh();
}

static void prvOnUnload(void)
{
    s_lbl_tab   = NULL;
    s_lbl_empty = NULL;
    for (uint32_t r = 0u; r < CL_VISIBLE_ROWS; r++) {
        s_rows[r] = s_row_top[r] = s_row_sub[r] = NULL;
    }
}

static void prvOnKey(uint16_t keycode, uint8_t pressed)
{
    uint32_t cnt = bw_cl_count(s_filter);
    bw_cl_entry_t e;
    if (pressed == 0u) return;

    switch (keycode) {
    case TPHONE_KEY_LEFT:
        s_filter = (bw_cl_type_t)((s_filter == 0u) ? 3u : (s_filter - 1u));
        s_sel = s_top = 0u;
        prvRefresh();
        break;
    case TPHONE_KEY_RIGHT:
        s_filter = (bw_cl_type_t)((s_filter + 1u) % 4u);
        s_sel = s_top = 0u;
        prvRefresh();
        break;
    case TPHONE_KEY_UP:
        if (cnt > 0u) {
            s_sel = (s_sel > 0u) ? (s_sel - 1u) : (cnt - 1u);
            prvRefresh();
        }
        break;
    case TPHONE_KEY_DOWN:
        if (cnt > 0u) {
            s_sel = (s_sel + 1u) % cnt;
            prvRefresh();
        }
        break;
    case TPHONE_KEY_CALL:
    case TPHONE_KEY_OK:
        if (cnt > 0u && bw_cl_get(s_filter, s_sel, &e) == 0) {
            bw_call_dial(e.number, 0u);
        }
        break;
    case TPHONE_KEY_LSK:
        bw_cl_clear();
        prvRefresh();
        break;
    case TPHONE_KEY_RSK:
    case TPHONE_KEY_BACK:
        (void)tphone_pm_pop();
        break;
    default:
        break;
    }
}

static void prvOnEvent(const tphone_event_t *ev)
{
    if (ev->id == TPHONE_EVT_CL_CHANGED) {
        prvRefresh();
    }
}

static const tphone_page_ops_t s_cl_ops = {
    .name      = "CALL_LOG",
    .on_load   = prvOnLoad,
    .on_appear = prvOnAppear,
    .on_unload = prvOnUnload,
    .on_key    = prvOnKey,
    .on_event  = prvOnEvent,
};

void tphone_page_cl_register(void)
{
    tphone_pm_register(TPHONE_PAGE_CL_LIST, &s_cl_ops);
}
