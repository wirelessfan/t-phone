/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : page_settings.c
Description : Device, audio, LittleFS storage and IME info screen.
***************************************************************************/

#include "tphone_ui_shell.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "bw_call_service.h"
#include "bw_tphone_store.h"
#include "bw_pb_service.h"
#include "bw_cl_service.h"
#include "bw_sms_service.h"
#include "bw_modem_if.h"
#include <stdio.h>

#define SET_ITEM_CNT 5u

static lv_obj_t *s_rows[SET_ITEM_CNT];
static lv_obj_t *s_vals[SET_ITEM_CNT];
static uint32_t  s_sel = 0u;

static void prvRefresh(void)
{
    const bw_call_ctx_t *ctx = bw_call_get_ctx();
    uint32_t mounted = 0u, tot_kb = 0u, used_kb = 0u;
    char buf[40];

    bw_tphone_store_get_lfs_stats(&mounted, &tot_kb, &used_kb);

    for (uint32_t i = 0u; i < SET_ITEM_CNT; i++) {
        uint8_t active = (i == s_sel);
        lv_obj_set_style_bg_color(s_rows[i], lv_color_hex(active ? 0x2563EB : 0x1E293B), 0);
        lv_obj_set_style_border_color(s_rows[i], lv_color_hex(active ? 0x60A5FA : 0x334155), 0);
    }

    snprintf(buf, sizeof(buf), "< %u / 10 >", (unsigned)ctx->vol);
    lv_label_set_text(s_vals[0], buf);

    lv_label_set_text(s_vals[1], ctx->wifi_on ? "\xe5\xb7\xb2\xe5\xbc\x80\xe5\x90\xaf" : "\xe5\xb7\xb2\xe5\x85\xb3\xe9\x97\xad"); /* 已开启 / 已关闭 */

    snprintf(buf, sizeof(buf), "%s %lu/%luKB",
             mounted ? "RW" : "NO", (unsigned long)used_kb, (unsigned long)tot_kb);
    lv_label_set_text(s_vals[2], buf);

    snprintf(buf, sizeof(buf), "\xe8\x81\x94:%lu \xe8\xae\xb0:%lu \xe7\x9f\xad:%lu",
             (unsigned long)bw_pb_count(),
             (unsigned long)bw_cl_count(BW_CL_FILTER_ALL),
             (unsigned long)(bw_sms_count(BW_SMS_BOX_INBOX) + bw_sms_count(BW_SMS_BOX_OUTBOX)));
    lv_label_set_text(s_vals[3], buf);

    bw_modem_status_t mdm;
    bw_modem_get_status(&mdm);
    if (mdm.voice_ul_cnt > 0u || mdm.voice_dl_cnt > 0u) {
        snprintf(buf, sizeof(buf), "VoNR %lu/%lu",
                 (unsigned long)mdm.voice_ul_cnt, (unsigned long)mdm.voice_dl_cnt);
    } else if (mdm.mdm_chan_ready != 0u) {
        snprintf(buf, sizeof(buf), "%s \xe5\xb0\xb1\xe7\xbb\xaa", mdm.ims_reg ? "VoNR" : "IPC"); /* 就绪 */
    } else {
        snprintf(buf, sizeof(buf), "\xe6\x9c\xac\xe5\x9c\xb0\xe6\xa8\xa1\xe6\x8b\x9f"); /* 本地模拟 */
    }
    lv_label_set_text(s_vals[4], buf);
}

static void prvOnLoad(lv_obj_t *root, const void *arg)
{
    static const char *const k_names[SET_ITEM_CNT] = {
        "\xe9\x9f\xb3\xe9\x87\x8f",         /* 音量 */
        "WiFi",
        "LittleFS",
        "\xe5\xad\x98\xe5\x82\xa8\xe8\xae\xb0\xe5\xbd\x95", /* 存储记录 */
        "IMS/\xe8\xaf\xad\xe9\x9f\xb3"                       /* IMS/语音 */
    };
    lv_obj_t *hdr;
    (void)arg;

    hdr = lv_label_create(root);
    lv_label_set_text(hdr, "\xe7\xb3\xbb\xe7\xbb\x9f\xe8\xae\xbe\xe7\xbd\xae"); /* 系统设置 */
    lv_obj_set_style_text_color(hdr, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(hdr, &bw_font_gb2312_16, 0);
    lv_obj_set_pos(hdr, 10, 6);

    for (uint32_t i = 0u; i < SET_ITEM_CNT; i++) {
        lv_obj_t *row = lv_obj_create(root);
        lv_obj_t *nm;
        lv_obj_t *val;

        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 224, 42);
        lv_obj_set_pos(row, 8, 30 + (lv_coord_t)(i * 46u));
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 6, 0);
        lv_obj_set_style_border_width(row, 1, 0);

        nm = lv_label_create(row);
        lv_label_set_text(nm, k_names[i]);
        lv_obj_set_style_text_color(nm, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(nm, &bw_font_gb2312_16, 0);
        lv_obj_align(nm, LV_ALIGN_LEFT_MID, 10, 0);

        val = lv_label_create(row);
        lv_obj_set_style_text_color(val, lv_color_hex(0x93C5FD), 0);
        lv_obj_set_style_text_font(val, &bw_font_gb2312_16, 0);
        lv_obj_align(val, LV_ALIGN_RIGHT_MID, -10, 0);

        s_rows[i] = row;
        s_vals[i] = val;
    }
}

static void prvOnAppear(void)
{
    tphone_shell_set_softkeys("", "\xe5\x88\x87\xe6\x8d\xa2", "\xe8\xbf\x94\xe5\x9b\x9e"); /* "" | 切换 | 返回 */
    prvRefresh();
}

static void prvOnUnload(void)
{
    for (uint32_t i = 0u; i < SET_ITEM_CNT; i++) {
        s_rows[i] = NULL;
        s_vals[i] = NULL;
    }
}

static void prvOnKey(uint16_t keycode, uint8_t pressed)
{
    const bw_call_ctx_t *ctx = bw_call_get_ctx();
    if (pressed == 0u) return;

    switch (keycode) {
    case TPHONE_KEY_UP:
        s_sel = (s_sel > 0u) ? (s_sel - 1u) : (SET_ITEM_CNT - 1u);
        prvRefresh();
        break;
    case TPHONE_KEY_DOWN:
        s_sel = (s_sel + 1u) % SET_ITEM_CNT;
        prvRefresh();
        break;
    case TPHONE_KEY_LEFT:
        if (s_sel == 0u) bw_call_vol_delta(-1);
        else if (s_sel == 1u) bw_call_set_wifi((uint8_t)(ctx->wifi_on == 0u));
        prvRefresh();
        break;
    case TPHONE_KEY_RIGHT:
    case TPHONE_KEY_OK:
        if (s_sel == 0u) bw_call_vol_delta(1);
        else if (s_sel == 1u) bw_call_set_wifi((uint8_t)(ctx->wifi_on == 0u));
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
    if (ev->id == TPHONE_EVT_SYS_CHANGED) {
        prvRefresh();
    }
}

static const tphone_page_ops_t s_settings_ops = {
    .name      = "SETTINGS",
    .on_load   = prvOnLoad,
    .on_appear = prvOnAppear,
    .on_unload = prvOnUnload,
    .on_key    = prvOnKey,
    .on_event  = prvOnEvent,
};

void tphone_page_settings_register(void)
{
    tphone_pm_register(TPHONE_PAGE_SETTINGS, &s_settings_ops);
}
