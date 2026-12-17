/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_page_mgr.h
Description : Stack-based PageManager with modal preemption for T-Phone MMI.
***************************************************************************/
#ifndef TPHONE_PAGE_MGR_H
#define TPHONE_PAGE_MGR_H

#include "tphone_eventbus.h"
#include "lvgl.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TPHONE_PAGE_NONE = 0,
    TPHONE_PAGE_IDLE,
    TPHONE_PAGE_DIALER,
    TPHONE_PAGE_INCALL,
    TPHONE_PAGE_MENU,
    TPHONE_PAGE_PB_LIST,
    TPHONE_PAGE_PB_EDIT,
    TPHONE_PAGE_CL_LIST,
    TPHONE_PAGE_SMS_LIST,
    TPHONE_PAGE_SMS_VIEW,
    TPHONE_PAGE_SMS_COMPOSE,
    TPHONE_PAGE_SETTINGS,
    TPHONE_PAGE_MAX
} tphone_page_id_t;

typedef struct {
    const char *name;
    void (*on_load)(lv_obj_t *root, const void *arg);
    void (*on_appear)(void);
    void (*on_disappear)(void);
    void (*on_unload)(void);
    void (*on_key)(uint16_t keycode, uint8_t pressed);
    void (*on_event)(const tphone_event_t *ev);
} tphone_page_ops_t;

void tphone_pm_init(lv_obj_t *viewport);
void tphone_pm_register(tphone_page_id_t id, const tphone_page_ops_t *ops);

int  tphone_pm_push(tphone_page_id_t id, const void *arg);
int  tphone_pm_pop(void);
int  tphone_pm_pop_to_root(void);
int  tphone_pm_replace(tphone_page_id_t id, const void *arg);

/* High-priority modal preemption (e.g. Incoming Call interrupting SMS/Menu) */
int  tphone_pm_preempt_push(tphone_page_id_t id, const void *arg);
int  tphone_pm_preempt_pop(void);
int  tphone_pm_is_preempting(void);

tphone_page_id_t tphone_pm_current(void);
int              tphone_pm_depth(void);
void             tphone_pm_handle_key(uint16_t keycode, uint8_t pressed);
void             tphone_pm_dispatch_event(const tphone_event_t *ev);
void             tphone_pm_dump_stack(char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* TPHONE_PAGE_MGR_H */
