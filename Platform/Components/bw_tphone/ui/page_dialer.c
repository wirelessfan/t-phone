/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_dialer.c
Description : Number entry dialer with live Phonebook Caller ID preview.
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_keys.h"
#include "bw_pb_service.h"
#include "bw_call_service.h"
#include <stdio.h>
#include <string.h>

static char      s_buf[28];
static lv_obj_t *s_lbl_num;
static lv_obj_t *s_lbl_match;

static void prvRefresh(void)
{
    bw_pb_entry_t pb;
    bw_call_sync_dial_buf(s_buf);
    if (s_lbl_num != NULL) {
        lv_label_set_text(s_lbl_num, s_buf[0] ? s_buf : "Enter Number...");
    }
    if (s_lbl_match != NULL) {
        if (s_buf[0] != '\0' && bw_pb_find_by_number(s_buf, &pb) == 0) {
            char m[80];
            snprintf(m, sizeof(m), "%s (%s)", pb.name, pb.number);
            lv_label_set_text(s_lbl_match, m);
            lv_obj_set_style_text_color(s_lbl_match, lv_color_hex(0x34D399), 0);
        } else {
            lv_label_set_text(s_lbl_match, "\xe6\x8c\x89\xe6\x8b\xa8\xe5\x8f\xb7\xe9\x94\xae\xe6\x88\x96\xe7\xa1\xae\xe8\xae\xa4\xe5\x91\xbc\xe5\x8f\xab"); /* 按拨号键或确认呼叫 */
            lv_obj_set_style_text_color(s_lbl_match, lv_color_hex(0x94A3B8), 0);
        }
    }
    tphone_shell_set_softkeys("\xe4\xbf\x9d\xe5\xad\x98", "\xe5\x91\xbc\xe5\x8f\xab",
                              s_buf[0] ? "\xe5\x88\xa0\xe9\x99\xa4" : "\xe8\xbf\x94\xe5\x9b\x9e"); /* 保存 | 呼叫 | 删除 / 返回 */
}

static void prvOnLoad(lv_obj_t *root, const void *arg)
{
    lv_obj_t *box;
    lv_obj_t *title;

    memset(s_buf, 0, sizeof(s_buf));
    if (arg != NULL) {
        strncpy(s_buf, (const char *)arg, sizeof(s_buf) - 1u);
    }

    title = lv_label_create(root);
    lv_label_set_text(title, "\xe6\x8b\xa8\xe5\x8f\xb7\xe7\x9b\x98"); /* 拨号盘 */
    lv_obj_set_style_text_color(title, lv_color_hex(0x93C5FD), 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 10, 8);

    box = lv_obj_create(root);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, 224, 92);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 34);
    lv_obj_set_style_bg_color(box, lv_color_hex(0x111827), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(0x334155), 0);
    lv_obj_set_style_radius(box, 8, 0);

    s_lbl_num = lv_label_create(box);
    lv_obj_set_width(s_lbl_num, 208);
    lv_label_set_long_mode(s_lbl_num, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(s_lbl_num, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_num, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(s_lbl_num, lv_color_hex(0xFFFFFF), 0);
    lv_obj_align(s_lbl_num, LV_ALIGN_CENTER, 0, 0);

    s_lbl_match = lv_label_create(root);
    lv_obj_set_width(s_lbl_match, 220);
    lv_obj_set_style_text_align(s_lbl_match, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_lbl_match, &bw_font_gb2312_16, 0);
    lv_obj_align(s_lbl_match, LV_ALIGN_TOP_MID, 0, 142);
}

static void prvOnAppear(void)
{
    prvRefresh();
}

static void prvOnUnload(void)
{
    s_lbl_num   = NULL;
    s_lbl_match = NULL;
    bw_call_sync_dial_buf("");
}

static void prvOnKey(uint16_t keycode, uint8_t pressed)
{
    size_t len;
    if (pressed == 0u) return;

    if ((keycode >= TPHONE_KEY_0 && keycode <= TPHONE_KEY_9) ||
        keycode == TPHONE_KEY_STAR || keycode == TPHONE_KEY_HASH) {
        len = strlen(s_buf);
        if (len + 1u < sizeof(s_buf)) {
            s_buf[len]      = (char)keycode;
            s_buf[len + 1u] = '\0';
            prvRefresh();
        }
        return;
    }

    if (keycode == TPHONE_KEY_RSK || keycode == TPHONE_KEY_BACK) {
        len = strlen(s_buf);
        if (len > 0u) {
            s_buf[len - 1u] = '\0';
            prvRefresh();
            if (s_buf[0] == '\0') {
                (void)tphone_pm_pop();
            }
        } else {
            (void)tphone_pm_pop();
        }
        return;
    }

    if (keycode == TPHONE_KEY_CALL || keycode == TPHONE_KEY_OK) {
        if (s_buf[0] != '\0') {
            char num[28];
            strncpy(num, s_buf, sizeof(num));
            num[sizeof(num) - 1u] = '\0';
            bw_call_dial(num, 0u);
            (void)tphone_pm_replace(TPHONE_PAGE_INCALL, NULL);
        }
        return;
    }

    if (keycode == TPHONE_KEY_LSK && s_buf[0] != '\0') {
        (void)tphone_pm_replace(TPHONE_PAGE_PB_EDIT, s_buf);
        return;
    }

    if (keycode == TPHONE_KEY_HANGUP) {
        (void)tphone_pm_pop();
    }
}

static const tphone_page_ops_t s_dialer_ops = {
    .name      = "DIALER",
    .on_load   = prvOnLoad,
    .on_appear = prvOnAppear,
    .on_unload = prvOnUnload,
    .on_key    = prvOnKey,
};

void tphone_page_dialer_register(void)
{
    tphone_pm_register(TPHONE_PAGE_DIALER, &s_dialer_ops);
}
