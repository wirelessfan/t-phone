/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_ime.c
Description : LVGL 9-key IME bar powered by SPIM (PY9K + T9 + ABC + 123).
***************************************************************************/

#include "tphone_ime.h"
#include "tphone_keys.h"
#include "bw_font_gb2312_16.h"
#include "spim_type.h"
#include "spim_ch_py9k.h"
#include "spim_english9k.h"
#include "FreeRTOS.h"
#include <stdio.h>
#include <string.h>

#define IME_MAX_PAGE_ITEMS 6u
#define IME_SYM_COUNT      12u

struct tphone_ime_s {
    lv_obj_t         *bar;
    lv_obj_t         *lbl_mode;
    lv_obj_t         *lbl_pre;
    lv_obj_t         *lbl_py;
    lv_obj_t         *lbl_cand;
    lv_obj_t         *ta;
    tphone_ime_mode_t mode;
    uint8_t           sym_open;
    uint8_t           cand_sel;
    uint8_t           py_sel;
    uint8_t           abc_key;
    uint8_t           abc_idx;
    uint32_t          abc_tick;
    SPIM_HANDLE_T     py_hdl;
    SPIM_HANDLE_T     en_hdl;
    SPIM_CONTENT_T    content;
};

static const char *const s_abc_map[10] = {
    " 0", ".,?!1", "abc2", "def3", "ghi4", "jkl5", "mno6", "pqrs7", "tuv8", "wxyz9"
};

static const char *const s_syms[IME_SYM_COUNT] = {
    "\xef\xbc\x8c", "\xe3\x80\x82", "\xef\xbc\x9f", "\xef\xbc\x81", /* ， 。 ？ ！ */
    "\xe3\x80\x81", ",", ".", "?", "!", ":", "-", "@"
};

static SPIM_UINT32 prvStrWidth(SPIM_UNICODE_T *ptr, SPIM_UINT32 len)
{
    SPIM_UINT32 w = 0u;
    if (ptr == NULL) return 0u;
    for (SPIM_UINT32 i = 0u; i < len; i++) {
        w += (ptr[i] >= 0x80u) ? 16u : 9u;
    }
    return w;
}

static size_t prvUtf16ItemToUtf8(const SPIM_UNICODE_T *src, size_t max_units,
                                 char *out, size_t cap, uint32_t *consumed_units)
{
    size_t pos = 0u;
    uint32_t i = 0u;
    while (i < max_units && src[i] != 0u) {
        uint32_t cp = src[i++];
        if (cp < 0x80u) {
            if (pos + 1u >= cap) break;
            out[pos++] = (char)cp;
        } else if (cp < 0x800u) {
            if (pos + 2u >= cap) break;
            out[pos++] = (char)(0xC0u | (cp >> 6));
            out[pos++] = (char)(0x80u | (cp & 0x3Fu));
        } else {
            if (pos + 3u >= cap) break;
            out[pos++] = (char)(0xE0u | (cp >> 12));
            out[pos++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
            out[pos++] = (char)(0x80u | (cp & 0x3Fu));
        }
    }
    if (i < max_units && src[i] == 0u) {
        i++;
    }
    out[pos] = '\0';
    if (consumed_units != NULL) *consumed_units = i;
    return pos;
}

static void prvInitEngines(tphone_ime_t *ime)
{
    SPIM_INIT_PARAMETER_T para;
    memset(&para, 0, sizeof(para));
    para.width_win      = 190u;
    para.width_chr      = 16u;
    para.width_spc      = 12u;
    para.string_width_f = prvStrWidth;
    para.type           = SPIM_TYPE_PINYIN_9KEY;

    ime->py_hdl = SPIM_CH_PY9K_Init(&para);
    ime->en_hdl = SPIM_SPELLS9K_InitEnglish(&para);
}

static void prvCallActiveEngine(tphone_ime_t *ime, SPIM_EVENT_T ev, const SPIM_EVENT_PARA_T *p)
{
    memset(&ime->content, 0, sizeof(ime->content));
    if (ime->mode == TPHONE_IME_MODE_PY9K && ime->py_hdl != NULL) {
        (void)SPIM_CH_PY9K_Handle((SPIM_HANDLE_T *)ime->py_hdl, ev, p, &ime->content);
    } else if (ime->mode == TPHONE_IME_MODE_EN9K && ime->en_hdl != NULL) {
        (void)SPIM_SPELLS9K_Handle((SPIM_HANDLE_T *)ime->en_hdl, ev, p, &ime->content);
    }
}

static void prvCommitUtf16(tphone_ime_t *ime, const SPIM_UNICODE_T *buf, uint32_t len)
{
    char utf8[128];
    if (ime->ta == NULL || buf == NULL || len == 0u) {
        return;
    }
    prvUtf16ItemToUtf8(buf, len, utf8, sizeof(utf8), NULL);
    if (utf8[0] != '\0') {
        lv_textarea_add_text(ime->ta, utf8);
    }
}

static void prvRefreshUi(tphone_ime_t *ime)
{
    char line_pre[64];
    char line_py[64];
    char line_cand[160];
    uint32_t pos = 0u;
    uint32_t item_off = 0u;

    if (ime->bar == NULL) {
        return;
    }

    lv_label_set_text(ime->lbl_mode, tphone_ime_mode_label(ime->mode));

    if (ime->sym_open != 0u) {
        lv_label_set_text(ime->lbl_pre, "\xe6\xa0\x87\xe7\x82\xb9 (*)"); /* 标点 (*) */
        lv_label_set_text(ime->lbl_py, "\xe7\xa1\xae\xe8\xae\xa4\xe4\xb8\x8a\xe5\xb1\x8f"); /* 确认上屏 */
        line_cand[0] = '\0';
        uint32_t start = (ime->cand_sel / 6u) * 6u;
        for (uint32_t i = start; i < IME_SYM_COUNT && i < start + 6u; i++) {
            char tmp[24];
            snprintf(tmp, sizeof(tmp), (i == ime->cand_sel) ? "[%s] " : "%s ", s_syms[i]);
            strncat(line_cand, tmp, sizeof(line_cand) - strlen(line_cand) - 1u);
        }
        lv_label_set_text(ime->lbl_cand, line_cand);
        return;
    }

    if (ime->mode == TPHONE_IME_MODE_ABC || ime->mode == TPHONE_IME_MODE_NUM) {
        lv_label_set_text(ime->lbl_pre, (ime->mode == TPHONE_IME_MODE_NUM) ? "123\xe6\x95\xb0\xe5\xad\x97" : "Abc\xe5\xad\x97\xe6\xaf\x8d");
        lv_label_set_text(ime->lbl_py, "#\xe5\x88\x87\xe6\x8d\xa2 *\xe7\xac\xa6\xe5\x8f\xb7"); /* #切换 *符号 */
        lv_label_set_text(ime->lbl_cand, "2:abc 3:def 4:ghi 5:jkl 6:mno ...");
        return;
    }

    if (ime->content.has_data == 0) {
        lv_label_set_text(ime->lbl_pre, (ime->mode == TPHONE_IME_MODE_PY9K) ? "\xe4\xb9\x9d\xe9\x94\xae\xe6\x8b\xbc\xe9\x9f\xb3" : "\xe8\x8b\xb1\xe6\x96\x87T9");
        lv_label_set_text(ime->lbl_py, "#\xe5\x88\x87\xe6\x8d\xa2 *\xe7\xac\xa6\xe5\x8f\xb7");
        lv_label_set_text(ime->lbl_cand, "\xe6\x8c\x89" "2-9\xe8\xbe\x93\xe5\x85\xa5\xef\xbc\x8c\xe7\xa1\xae\xe8\xae\xa4\xe9\x80\x89\xe8\xaf\x8d"); /* 按2-9输入，确认选词 */
        return;
    }

    /* Pre-edit (confirmed chars + active pinyin/t9 stem) */
    line_pre[0] = '\0';
    for (uint32_t off_p = 0u, part = 0u; off_p < SPIM_PRE_EDIT_LEN_MAX && part < 2u; part++) {
        char seg[48];
        uint32_t u = 0u;
        prvUtf16ItemToUtf8(&ime->content.pre_edit[off_p],
                           SPIM_PRE_EDIT_LEN_MAX - off_p, seg, sizeof(seg), &u);
        off_p += (u > 0u) ? u : 1u;
        if (seg[0] == '*') {
            memmove(seg, seg + 1u, strlen(seg));
        }
        if (seg[0] != '\0') {
            if (line_pre[0] != '\0') {
                strncat(line_pre, " ", sizeof(line_pre) - strlen(line_pre) - 1u);
            }
            strncat(line_pre, seg, sizeof(line_pre) - strlen(line_pre) - 1u);
        }
    }
    if (ime->mode == TPHONE_IME_MODE_PY9K && line_pre[0] == '\0' && ime->content.py_cnt > 0u) {
        uint32_t off_sel = 0u;
        for (uint32_t i = 0u; i <= ime->py_sel && i < ime->content.py_cnt; i++) {
            char py[20];
            uint32_t used = 0u;
            prvUtf16ItemToUtf8(&ime->content.py_choice[off_sel],
                               SPIM_PY_CHOICE_LEN_MAX - off_sel, py, sizeof(py), &used);
            off_sel += used;
            if (i == ime->py_sel) {
                snprintf(line_pre, sizeof(line_pre), "%s", py);
            }
        }
    }
    lv_label_set_text(ime->lbl_pre, line_pre[0] ? line_pre : "...");

    /* Pinyin choices row (if PY9K) */
    line_py[0] = '\0';
    item_off = 0u;
    if (ime->mode == TPHONE_IME_MODE_PY9K && ime->content.py_cnt > 0u) {
        for (uint32_t i = 0u; i < ime->content.py_cnt && i < 4u; i++) {
            char py[20];
            uint32_t used = 0u;
            prvUtf16ItemToUtf8(&ime->content.py_choice[item_off],
                               SPIM_PY_CHOICE_LEN_MAX - item_off, py, sizeof(py), &used);
            item_off += used;
            if (py[0] == '\0') break;
            char seg[28];
            snprintf(seg, sizeof(seg), (i == ime->py_sel) ? "[%s] " : "%s ", py);
            strncat(line_py, seg, sizeof(line_py) - strlen(line_py) - 1u);
        }
    }
    lv_label_set_text(ime->lbl_py, line_py);

    /* Candidates row */
    line_cand[0] = '\0';
    pos = 0u;
    item_off = 0u;
    if (ime->content.cand_cnt > 0u) {
        if ((ime->content.page_flag & SPIM_PAGE_FLAG_PREVIOUS) != 0u) {
            pos += (uint32_t)snprintf(line_cand + pos, sizeof(line_cand) - pos, "< ");
        }
        uint32_t shown = (ime->content.cand_cnt > IME_MAX_PAGE_ITEMS)
                             ? IME_MAX_PAGE_ITEMS
                             : ime->content.cand_cnt;
        for (uint32_t i = 0u; i < shown && pos + 8u < sizeof(line_cand); i++) {
            char cbuf[32];
            uint32_t used = 0u;
            prvUtf16ItemToUtf8(&ime->content.candidate[item_off],
                               SPIM_CANDIDATE_LEN_MAX - item_off, cbuf, sizeof(cbuf), &used);
            item_off += used;
            if (cbuf[0] == '\0') break;
            int n = snprintf(line_cand + pos, sizeof(line_cand) - pos,
                             (i == ime->cand_sel) ? "[%s] " : "%s ", cbuf);
            if (n > 0) pos += (uint32_t)n;
        }
        if ((ime->content.page_flag & SPIM_PAGE_FLAG_NEXT) != 0u && pos + 3u < sizeof(line_cand)) {
            snprintf(line_cand + pos, sizeof(line_cand) - pos, ">");
        }
    }
    lv_label_set_text(ime->lbl_cand, line_cand);
}

tphone_ime_t *tphone_ime_create(lv_obj_t *parent, lv_obj_t *target_ta,
                                tphone_ime_mode_t initial_mode)
{
    tphone_ime_t *ime = (tphone_ime_t *)pvPortMalloc(sizeof(tphone_ime_t));
    if (ime == NULL) {
        return NULL;
    }
    memset(ime, 0, sizeof(*ime));
    ime->ta   = target_ta;
    ime->mode = initial_mode;
    prvInitEngines(ime);

    ime->bar = lv_obj_create(parent);
    lv_obj_remove_style_all(ime->bar);
    lv_obj_set_size(ime->bar, 240, 56);
    lv_obj_align(ime->bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(ime->bar, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_bg_opa(ime->bar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ime->bar, 1, 0);
    lv_obj_set_style_border_side(ime->bar, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_color(ime->bar, lv_color_hex(0x3B82F6), 0);
    lv_obj_clear_flag(ime->bar, LV_OBJ_FLAG_SCROLLABLE);

    ime->lbl_mode = lv_label_create(ime->bar);
    lv_obj_set_pos(ime->lbl_mode, 4, 3);
    lv_obj_set_size(ime->lbl_mode, 34, 20);
    lv_obj_set_style_bg_color(ime->lbl_mode, lv_color_hex(0x2563EB), 0);
    lv_obj_set_style_bg_opa(ime->lbl_mode, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ime->lbl_mode, 4, 0);
    lv_obj_set_style_text_color(ime->lbl_mode, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(ime->lbl_mode, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ime->lbl_mode, &bw_font_gb2312_16, 0);

    ime->lbl_pre = lv_label_create(ime->bar);
    lv_obj_set_pos(ime->lbl_pre, 42, 3);
    lv_obj_set_width(ime->lbl_pre, 96);
    lv_label_set_long_mode(ime->lbl_pre, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_color(ime->lbl_pre, lv_color_hex(0x93C5FD), 0);
    lv_obj_set_style_text_font(ime->lbl_pre, &bw_font_gb2312_16, 0);

    ime->lbl_py = lv_label_create(ime->bar);
    lv_obj_set_pos(ime->lbl_py, 138, 3);
    lv_obj_set_width(ime->lbl_py, 98);
    lv_label_set_long_mode(ime->lbl_py, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_color(ime->lbl_py, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_text_align(ime->lbl_py, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_font(ime->lbl_py, &bw_font_gb2312_16, 0);

    ime->lbl_cand = lv_label_create(ime->bar);
    lv_obj_set_pos(ime->lbl_cand, 4, 28);
    lv_obj_set_width(ime->lbl_cand, 232);
    lv_label_set_long_mode(ime->lbl_cand, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_color(ime->lbl_cand, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_text_font(ime->lbl_cand, &bw_font_gb2312_16, 0);

    prvRefreshUi(ime);
    return ime;
}

void tphone_ime_destroy(tphone_ime_t *ime)
{
    if (ime == NULL) return;
    if (ime->py_hdl != NULL) {
        SPIM_CH_PY9K_term((SPIM_HANDLE_T *)ime->py_hdl);
        ime->py_hdl = NULL;
    }
    if (ime->en_hdl != NULL) {
        SPIM_SPELLS9K_Term(ime->en_hdl);
        ime->en_hdl = NULL;
    }
    vPortFree(ime);
}

void tphone_ime_set_target(tphone_ime_t *ime, lv_obj_t *ta, tphone_ime_mode_t mode)
{
    if (ime == NULL) return;
    prvCallActiveEngine(ime, SPIM_EVENT_CHAR_REMOVE_ALL, NULL);
    ime->ta       = ta;
    ime->mode     = mode;
    ime->sym_open = 0u;
    ime->cand_sel = 0u;
    ime->py_sel   = 0u;
    ime->abc_key  = 0u;
    prvRefreshUi(ime);
}

void tphone_ime_set_visible(tphone_ime_t *ime, bool visible)
{
    if (ime == NULL || ime->bar == NULL) return;
    if (visible) {
        lv_obj_clear_flag(ime->bar, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ime->bar, LV_OBJ_FLAG_HIDDEN);
    }
}

bool tphone_ime_is_composing(const tphone_ime_t *ime)
{
    if (ime == NULL) return false;
    return (ime->sym_open != 0u || ime->content.has_data != 0);
}

const char *tphone_ime_mode_label(tphone_ime_mode_t mode)
{
    switch (mode) {
    case TPHONE_IME_MODE_PY9K: return "\xe6\x8b\xbc"; /* 拼 */
    case TPHONE_IME_MODE_EN9K: return "T9";
    case TPHONE_IME_MODE_ABC:  return "Abc";
    case TPHONE_IME_MODE_NUM:  return "123";
    default:                   return "IME";
    }
}

static bool prvHandleAbcKey(tphone_ime_t *ime, uint16_t keycode)
{
    uint32_t now = lv_tick_get();
    uint8_t d = (uint8_t)(keycode - '0');
    const char *chars = s_abc_map[d];
    size_t n = strlen(chars);
    char str[2] = {0, 0};

    if (ime->ta == NULL) return true;
    if (ime->abc_key == d && (now - ime->abc_tick) < 900u) {
        ime->abc_idx = (uint8_t)((ime->abc_idx + 1u) % n);
        lv_textarea_del_char(ime->ta);
    } else {
        ime->abc_key = d;
        ime->abc_idx = 0u;
    }
    ime->abc_tick = now;
    str[0] = chars[ime->abc_idx];
    lv_textarea_add_text(ime->ta, str);
    return true;
}

bool tphone_ime_handle_key(tphone_ime_t *ime, uint16_t keycode, uint8_t pressed)
{
    SPIM_EVENT_PARA_T para;

    if (ime == NULL || pressed == 0u || ime->ta == NULL) {
        return false;
    }

    /* Cycle IME mode with '#' */
    if (keycode == TPHONE_KEY_HASH) {
        prvCallActiveEngine(ime, SPIM_EVENT_CHAR_REMOVE_ALL, NULL);
        ime->sym_open = 0u;
        ime->cand_sel = 0u;
        ime->py_sel   = 0u;
        ime->abc_key  = 0u;
        ime->mode     = (tphone_ime_mode_t)((ime->mode + 1u) % TPHONE_IME_MODE_COUNT);
        prvRefreshUi(ime);
        return true;
    }

    /* Toggle Symbol palette with '*' */
    if (keycode == TPHONE_KEY_STAR) {
        if (ime->mode == TPHONE_IME_MODE_NUM) {
            lv_textarea_add_text(ime->ta, "*");
            return true;
        }
        ime->sym_open = (uint8_t)(ime->sym_open == 0u);
        ime->cand_sel = 0u;
        prvRefreshUi(ime);
        return true;
    }

    /* Symbol picker navigation */
    if (ime->sym_open != 0u) {
        if (keycode == TPHONE_KEY_LEFT) {
            ime->cand_sel = (ime->cand_sel > 0u) ? (uint8_t)(ime->cand_sel - 1u) : (uint8_t)(IME_SYM_COUNT - 1u);
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_RIGHT) {
            ime->cand_sel = (uint8_t)((ime->cand_sel + 1u) % IME_SYM_COUNT);
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_OK) {
            lv_textarea_add_text(ime->ta, s_syms[ime->cand_sel]);
            ime->sym_open = 0u;
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_BACK || keycode == TPHONE_KEY_RSK) {
            ime->sym_open = 0u;
            prvRefreshUi(ime);
            return true;
        }
        return true;
    }

    /* Digit keys 0..9 */
    if (keycode >= TPHONE_KEY_0 && keycode <= TPHONE_KEY_9) {
        if (ime->mode == TPHONE_IME_MODE_NUM) {
            char s[2] = {(char)keycode, '\0'};
            lv_textarea_add_text(ime->ta, s);
            return true;
        }
        if (ime->mode == TPHONE_IME_MODE_ABC) {
            return prvHandleAbcKey(ime, keycode);
        }
        if (keycode == TPHONE_KEY_0) {
            if (ime->content.has_data != 0 && ime->content.cand_cnt > 0u) {
                para.select = (SPIM_INT8)ime->cand_sel;
                prvCallActiveEngine(ime, SPIM_EVENT_CAND_SELECT, &para);
                if (ime->content.commit_len > 0u) {
                    prvCommitUtf16(ime, ime->content.commit, ime->content.commit_len);
                }
            } else {
                lv_textarea_add_text(ime->ta, " ");
            }
            ime->cand_sel = 0u;
            ime->py_sel   = 0u;
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_1) {
            /* Direct punctuation ',' or '.' if not composing */
            if (ime->content.has_data == 0) {
                lv_textarea_add_text(ime->ta, ".");
                return true;
            }
        }
        para.append = (SPIM_INT8)keycode;
        prvCallActiveEngine(ime, SPIM_EVENT_CHAR_APPEND, &para);
        ime->cand_sel = 0u;
        ime->py_sel   = 0u;
        prvRefreshUi(ime);
        return true;
    }

    /* While SPIM has active candidates/composing buffer */
    if ((ime->mode == TPHONE_IME_MODE_PY9K || ime->mode == TPHONE_IME_MODE_EN9K) &&
        ime->content.has_data != 0) {
        if (keycode == TPHONE_KEY_RIGHT) {
            if (ime->cand_sel + 1u < ime->content.cand_cnt &&
                ime->cand_sel + 1u < IME_MAX_PAGE_ITEMS) {
                ime->cand_sel++;
            } else if ((ime->content.page_flag & SPIM_PAGE_FLAG_NEXT) != 0u) {
                prvCallActiveEngine(ime, SPIM_EVENT_PAGE_NEXT, NULL);
                ime->cand_sel = 0u;
            }
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_LEFT) {
            if (ime->cand_sel > 0u) {
                ime->cand_sel--;
            } else if ((ime->content.page_flag & SPIM_PAGE_FLAG_PREVIOUS) != 0u) {
                prvCallActiveEngine(ime, SPIM_EVENT_PAGE_PREVIOUS, NULL);
                ime->cand_sel = (ime->content.cand_cnt > 0u) ? (uint8_t)(ime->content.cand_cnt - 1u) : 0u;
                if (ime->cand_sel >= IME_MAX_PAGE_ITEMS) ime->cand_sel = IME_MAX_PAGE_ITEMS - 1u;
            }
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_DOWN && ime->mode == TPHONE_IME_MODE_PY9K && ime->content.py_cnt > 1u) {
            ime->py_sel = (uint8_t)((ime->py_sel + 1u) % ime->content.py_cnt);
            para.select = (SPIM_INT8)ime->py_sel;
            prvCallActiveEngine(ime, SPIM_EVENT_PINYIN_SELECT, &para);
            ime->cand_sel = 0u;
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_UP && ime->mode == TPHONE_IME_MODE_PY9K && ime->content.py_cnt > 1u) {
            ime->py_sel = (ime->py_sel > 0u) ? (uint8_t)(ime->py_sel - 1u) : (uint8_t)(ime->content.py_cnt - 1u);
            para.select = (SPIM_INT8)ime->py_sel;
            prvCallActiveEngine(ime, SPIM_EVENT_PINYIN_SELECT, &para);
            ime->cand_sel = 0u;
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_OK) {
            if (ime->content.cand_cnt > 0u) {
                para.select = (SPIM_INT8)ime->cand_sel;
                prvCallActiveEngine(ime, SPIM_EVENT_CAND_SELECT, &para);
            } else {
                prvCallActiveEngine(ime, SPIM_EVENT_COMMIT_INPUT, NULL);
            }
            if (ime->content.commit_len > 0u) {
                prvCommitUtf16(ime, ime->content.commit, ime->content.commit_len);
            }
            ime->cand_sel = 0u;
            ime->py_sel   = 0u;
            prvRefreshUi(ime);
            return true;
        }
        if (keycode == TPHONE_KEY_BACK || keycode == TPHONE_KEY_RSK) {
            prvCallActiveEngine(ime, SPIM_EVENT_CHAR_REMOVE, NULL);
            ime->cand_sel = 0u;
            ime->py_sel   = 0u;
            prvRefreshUi(ime);
            return true;
        }
    }

    /* Delete from textarea if BACK or RSK pressed when not composing */
    if (keycode == TPHONE_KEY_BACK || keycode == TPHONE_KEY_RSK) {
        const char *cur = lv_textarea_get_text(ime->ta);
        if (cur != NULL && cur[0] != '\0') {
            lv_textarea_del_char(ime->ta);
            return true;
        }
        return false;
    }

    return false;
}

int tphone_ime_selftest_query(const char *digits, int english, char *out_utf8, size_t cap)
{
    SPIM_INIT_PARAMETER_T para;
    SPIM_HANDLE_T h;
    SPIM_CONTENT_T content;
    SPIM_EVENT_PARA_T ep;
    uint32_t off = 0u;
    size_t pos = 0u;

    if (digits == NULL || out_utf8 == NULL || cap == 0u) return -1;
    out_utf8[0] = '\0';

    memset(&para, 0, sizeof(para));
    para.width_win      = 220u;
    para.width_chr      = 16u;
    para.width_spc      = 12u;
    para.string_width_f = prvStrWidth;
    para.type           = SPIM_TYPE_PINYIN_9KEY;

    h = english ? SPIM_SPELLS9K_InitEnglish(&para) : SPIM_CH_PY9K_Init(&para);
    if (h == NULL) return -1;

    for (size_t i = 0u; digits[i] != '\0'; i++) {
        memset(&content, 0, sizeof(content));
        ep.append = (SPIM_INT8)digits[i];
        if (english) {
            (void)SPIM_SPELLS9K_Handle((SPIM_HANDLE_T *)h, SPIM_EVENT_CHAR_APPEND, &ep, &content);
        } else {
            (void)SPIM_CH_PY9K_Handle((SPIM_HANDLE_T *)h, SPIM_EVENT_CHAR_APPEND, &ep, &content);
        }
    }

    for (uint32_t i = 0u; i < content.cand_cnt && i < 8u && pos + 8u < cap; i++) {
        char item[32];
        uint32_t used = 0u;
        prvUtf16ItemToUtf8(&content.candidate[off], SPIM_CANDIDATE_LEN_MAX - off,
                           item, sizeof(item), &used);
        off += used;
        if (item[0] == '\0') break;
        int n = snprintf(out_utf8 + pos, cap - pos, "%s%s", (i > 0u) ? "|" : "", item);
        if (n > 0) pos += (size_t)n;
    }

    if (english) {
        SPIM_SPELLS9K_Term(h);
    } else {
        SPIM_CH_PY9K_term((SPIM_HANDLE_T *)h);
    }
    return (int)content.cand_cnt;
}
