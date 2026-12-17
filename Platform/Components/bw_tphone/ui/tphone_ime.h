/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_ime.h
Description : LVGL 9-key IME bar powered by SPIM (PY9K + T9 + ABC + 123).
***************************************************************************/
#ifndef TPHONE_IME_H
#define TPHONE_IME_H

#include "lvgl.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TPHONE_IME_MODE_PY9K = 0,
    TPHONE_IME_MODE_EN9K,
    TPHONE_IME_MODE_ABC,
    TPHONE_IME_MODE_NUM,
    TPHONE_IME_MODE_COUNT
} tphone_ime_mode_t;

typedef struct tphone_ime_s tphone_ime_t;

tphone_ime_t *tphone_ime_create(lv_obj_t *parent, lv_obj_t *target_ta,
                                tphone_ime_mode_t initial_mode);
void          tphone_ime_destroy(tphone_ime_t *ime);
void          tphone_ime_set_target(tphone_ime_t *ime, lv_obj_t *ta, tphone_ime_mode_t mode);
void          tphone_ime_set_visible(tphone_ime_t *ime, bool visible);
bool          tphone_ime_handle_key(tphone_ime_t *ime, uint16_t keycode, uint8_t pressed);
bool          tphone_ime_is_composing(const tphone_ime_t *ime);
const char   *tphone_ime_mode_label(tphone_ime_mode_t mode);

/* Standalone CLI self-test helper */
int tphone_ime_selftest_query(const char *digits, int english, char *out_utf8, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* TPHONE_IME_H */
