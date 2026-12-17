/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_menu.c
Description : Chinese Main Menu launcher for U560 T-Phone (OLED dark style).
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_pb_service.h"
#include "bw_cl_service.h"
#include "bw_sms_service.h"
#include <stdio.h>

#define MENU_ITEM_CNT 4u

static const char *const s_labels[MENU_ITEM_CNT] = {
    "1. \xe8\x81\x94\xe7\xb3\xbb\xe4\xba\xba",     /* 1. 联系人 */
    "2. \xe9\x80\x9a\xe8\xaf\x9d\xe8\xae\xb0\xe5\xbd\x95", /* 2. 通话记录 */
    "3. \xe7\x9f\xad\xe4\xbf\xa1\xe6\x81\xaf",     /* 3. 短信息 */
    "4. \xe7\xb3\xbb\xe7\xbb\x9f\xe8\xae\xbe\xe7\xbd\xae"  /* 4. 系统设置 */
};

static const tphone_page_id_t s_targets[MENU_ITEM_CNT] = {
    TPHONE_PAGE_PB_LIST,
    TPHONE_PAGE_CL_LIST,
    TPHONE_PAGE_SMS_LIST,
    TPHONE_PAGE_SETTINGS
};

static lv_obj_t *s_rows[MENU_ITEM_CNT];
static lv_obj_t *s_badges[MENU_ITEM_CNT];
static uint32_t  s_sel = 0u;

static void prvRefresh(void)
{
    char buf[24];
    for (uint32_t i = 0u; i < MENU_ITEM_CNT; i++) {
        uint8_t active = (i == s_sel);
        lv_obj_set_style_bg_color(s_rows[i],
                                  lv_color_hex(active ? 0x2563EB : 0x111827), 0);
        lv_obj_set_style_border_color(s_rows[i],
                                      lv_color_hex(active ? 0x60A5FA : 0x1F2937), 0);
    }
    snprintf(buf, sizeof(buf), "%lu", (unsigned long)bw_pb_count());
    lv_label_set_text(s_badges[0], buf);
    snprintf(buf, sizeof(buf), "%lu", (unsigned long)bw_cl_count(BW_CL_FILTER_ALL));
    lv_label_set_text(s_badges[1], buf);
    snprintf(buf, sizeof(buf), "%lu/%lu",
             (unsigned long)bw_sms_unread_count(),
             (unsigned long)bw_sms_count(BW_SMS_BOX_INBOX));
    lv_label_set_text(s_badges[2], buf);
    lv_label_set_text(s_badges[3], "5G");
}

static void prvOpenSelected(uint32_t idx)
{
    if (idx < MENU_ITEM_CNT) {
        s_sel = idx;
        (void)tphone_pm_push(s_targets[idx], NULL);
    }
}

static void prvOnLoad(lv_obj_t *root, const void *arg)
{
    lv_obj_t *hdr;
    (void)arg;

    lv_obj_set_style_bg_color(root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

    hdr = lv_label_create(root);
    lv_label_set_text(hdr, "\xe4\xb8\xbb\xe8\x8f\x9c\xe5\x8d\x95"); /* 主菜单 */
    lv_obj_set_style_text_color(hdr, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(hdr, &bw_font_gb2312_16, 0);
    lv_obj_align(hdr, LV_ALIGN_TOP_LEFT, 12, 8);

    for (uint32_t i = 0u; i < MENU_ITEM_CNT; i++) {
        lv_obj_t *row = lv_obj_create(root);
        lv_obj_t *lbl;
        lv_obj_t *bdg;
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 220, 48);
        lv_obj_set_pos(row, 10, 36 + (lv_coord_t)(i * 55u));
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_border_width(row, 1, 0);

        lbl = lv_label_create(row);
        lv_label_set_text(lbl, s_labels[i]);
        lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(lbl, &bw_font_gb2312_16, 0);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 12, 0);

        bdg = lv_label_create(row);
        lv_obj_set_style_text_color(bdg, lv_color_hex(0xCBD5E1), 0);
        lv_obj_set_style_text_font(bdg, &lv_font_montserrat_12, 0);
        lv_obj_align(bdg, LV_ALIGN_RIGHT_MID, -12, 0);

        s_rows[i]   = row;
        s_badges[i] = bdg;
    }
}

static void prvOnAppear(void)
{
    tphone_shell_set_softkeys("\xe6\x89\x93\xe5\xbc\x80", "\xe7\xa1\xae\xe8\xae\xa4", "\xe8\xbf\x94\xe5\x9b\x9e"); /* 打开 | 确认 | 返回 */
    prvRefresh();
}

static void prvOnUnload(void)
{
    for (uint32_t i = 0u; i < MENU_ITEM_CNT; i++) {
        s_rows[i]   = NULL;
        s_badges[i] = NULL;
    }
}

static void prvOnKey(uint16_t keycode, uint8_t pressed)
{
    if (pressed == 0u) return;

    if (keycode >= '1' && keycode <= '4') {
        prvOpenSelected((uint32_t)(keycode - '1'));
        return;
    }
    switch (keycode) {
    case TPHONE_KEY_UP:
        s_sel = (s_sel > 0u) ? (s_sel - 1u) : (MENU_ITEM_CNT - 1u);
        prvRefresh();
        break;
    case TPHONE_KEY_DOWN:
        s_sel = (s_sel + 1u) % MENU_ITEM_CNT;
        prvRefresh();
        break;
    case TPHONE_KEY_LSK:
    case TPHONE_KEY_OK:
        prvOpenSelected(s_sel);
        break;
    case TPHONE_KEY_RSK:
    case TPHONE_KEY_BACK:
        (void)tphone_pm_pop();
        break;
    default:
        break;
    }
}

static const tphone_page_ops_t s_menu_ops = {
    .name      = "MENU",
    .on_load   = prvOnLoad,
    .on_appear = prvOnAppear,
    .on_unload = prvOnUnload,
    .on_key    = prvOnKey,
};

void tphone_page_menu_register(void)
{
    tphone_pm_register(TPHONE_PAGE_MENU, &s_menu_ops);
}
