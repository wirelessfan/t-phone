/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_page_mgr.c
Description : Stack-based PageManager with modal preemption for T-Phone MMI.
***************************************************************************/

#include "tphone_page_mgr.h"
#include "basic_io.h"
#include <stdio.h>
#include <string.h>

#define TPHONE_PM_STACK_MAX 8u

typedef struct {
    tphone_page_id_t id;
    lv_obj_t        *root;
    uint8_t          is_preempt;
} pm_slot_t;

static lv_obj_t                *s_viewport = NULL;
static const tphone_page_ops_t *s_registry[TPHONE_PAGE_MAX];
static pm_slot_t                s_stack[TPHONE_PM_STACK_MAX];
static uint32_t                 s_depth = 0u;

static const tphone_page_ops_t *prvOps(tphone_page_id_t id)
{
    if (id <= TPHONE_PAGE_NONE || id >= TPHONE_PAGE_MAX) {
        return NULL;
    }
    return s_registry[id];
}

static lv_obj_t *prvCreatePageRoot(void)
{
    lv_obj_t *obj = lv_obj_create(s_viewport);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(obj, 0, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

static int prvPushInternal(tphone_page_id_t id, const void *arg, uint8_t is_preempt)
{
    const tphone_page_ops_t *ops = prvOps(id);
    const tphone_page_ops_t *prev_ops;
    lv_obj_t *root;

    if (s_viewport == NULL || ops == NULL || s_depth >= TPHONE_PM_STACK_MAX) {
        return -1;
    }

    if (s_depth > 0u) {
        pm_slot_t *top = &s_stack[s_depth - 1u];
        prev_ops = prvOps(top->id);
        if (prev_ops != NULL && prev_ops->on_disappear != NULL) {
            prev_ops->on_disappear();
        }
        if (top->root != NULL) {
            lv_obj_add_flag(top->root, LV_OBJ_FLAG_HIDDEN);
        }
    }

    root = prvCreatePageRoot();
    s_stack[s_depth].id         = id;
    s_stack[s_depth].root       = root;
    s_stack[s_depth].is_preempt = is_preempt;
    s_depth++;

    if (ops->on_load != NULL) {
        ops->on_load(root, arg);
    }
    if (ops->on_appear != NULL) {
        ops->on_appear();
    }
    return 0;
}

void tphone_pm_init(lv_obj_t *viewport)
{
    s_viewport = viewport;
    s_depth    = 0u;
    memset(s_registry, 0, sizeof(s_registry));
    memset(s_stack, 0, sizeof(s_stack));
}

void tphone_pm_register(tphone_page_id_t id, const tphone_page_ops_t *ops)
{
    if (id > TPHONE_PAGE_NONE && id < TPHONE_PAGE_MAX) {
        s_registry[id] = ops;
    }
}

int tphone_pm_push(tphone_page_id_t id, const void *arg)
{
    return prvPushInternal(id, arg, 0u);
}

int tphone_pm_pop(void)
{
    pm_slot_t *top;
    const tphone_page_ops_t *ops;

    if (s_depth <= 1u) {
        return -1;
    }

    top = &s_stack[s_depth - 1u];
    ops = prvOps(top->id);
    if (ops != NULL && ops->on_disappear != NULL) {
        ops->on_disappear();
    }
    if (ops != NULL && ops->on_unload != NULL) {
        ops->on_unload();
    }
    if (top->root != NULL) {
        lv_obj_del(top->root);
        top->root = NULL;
    }
    top->id         = TPHONE_PAGE_NONE;
    top->is_preempt = 0u;
    s_depth--;

    top = &s_stack[s_depth - 1u];
    if (top->root != NULL) {
        lv_obj_clear_flag(top->root, LV_OBJ_FLAG_HIDDEN);
    }
    ops = prvOps(top->id);
    if (ops != NULL && ops->on_appear != NULL) {
        ops->on_appear();
    }
    return 0;
}

int tphone_pm_pop_to_root(void)
{
    while (s_depth > 1u) {
        if (tphone_pm_pop() != 0) {
            return -1;
        }
    }
    return 0;
}

int tphone_pm_replace(tphone_page_id_t id, const void *arg)
{
    if (s_depth == 0u) {
        return prvPushInternal(id, arg, 0u);
    }
    if (s_depth == 1u) {
        pm_slot_t *top = &s_stack[0];
        const tphone_page_ops_t *old_ops = prvOps(top->id);
        if (old_ops != NULL && old_ops->on_disappear != NULL) {
            old_ops->on_disappear();
        }
        if (old_ops != NULL && old_ops->on_unload != NULL) {
            old_ops->on_unload();
        }
        if (top->root != NULL) {
            lv_obj_del(top->root);
        }
        s_depth = 0u;
        return prvPushInternal(id, arg, 0u);
    }
    (void)tphone_pm_pop();
    return prvPushInternal(id, arg, 0u);
}

int tphone_pm_preempt_push(tphone_page_id_t id, const void *arg)
{
    const tphone_page_ops_t *ops = prvOps(id);
    int rc;
    if (s_depth > 0u && s_stack[s_depth - 1u].is_preempt != 0u &&
        s_stack[s_depth - 1u].id == id) {
        if (ops != NULL && ops->on_appear != NULL) {
            ops->on_appear();
        }
        return 0;
    }
    rc = prvPushInternal(id, arg, 1u);
    if (rc == 0) {
        io_printf("[tphone_pm] preempt -> %s (depth=%lu)\r\n",
                  (ops && ops->name) ? ops->name : "?", (unsigned long)s_depth);
    }
    return rc;
}

int tphone_pm_preempt_pop(void)
{
    int rc;
    if (s_depth <= 1u || s_stack[s_depth - 1u].is_preempt == 0u) {
        return -1;
    }
    rc = tphone_pm_pop();
    if (rc == 0 && s_depth > 0u) {
        const tphone_page_ops_t *ops = prvOps(s_stack[s_depth - 1u].id);
        io_printf("[tphone_pm] restore -> %s (depth=%lu)\r\n",
                  (ops && ops->name) ? ops->name : "?", (unsigned long)s_depth);
    }
    return rc;
}

int tphone_pm_is_preempting(void)
{
    return (s_depth > 0u && s_stack[s_depth - 1u].is_preempt != 0u) ? 1 : 0;
}

tphone_page_id_t tphone_pm_current(void)
{
    if (s_depth == 0u) {
        return TPHONE_PAGE_NONE;
    }
    return s_stack[s_depth - 1u].id;
}

int tphone_pm_depth(void)
{
    return (int)s_depth;
}

void tphone_pm_handle_key(uint16_t keycode, uint8_t pressed)
{
    if (s_depth == 0u) {
        return;
    }
    const tphone_page_ops_t *ops = prvOps(s_stack[s_depth - 1u].id);
    if (ops != NULL && ops->on_key != NULL) {
        ops->on_key(keycode, pressed);
    }
}

void tphone_pm_dispatch_event(const tphone_event_t *ev)
{
    if (ev == NULL) {
        return;
    }
    /* Notify top page (and if non-top pages need live refresh, they refresh on on_appear) */
    if (s_depth > 0u) {
        const tphone_page_ops_t *ops = prvOps(s_stack[s_depth - 1u].id);
        if (ops != NULL && ops->on_event != NULL) {
            ops->on_event(ev);
        }
    }
}

void tphone_pm_dump_stack(char *buf, size_t cap)
{
    size_t pos = 0u;
    if (buf == NULL || cap == 0u) {
        return;
    }
    buf[0] = '\0';
    for (uint32_t i = 0u; i < s_depth; i++) {
        const tphone_page_ops_t *ops = prvOps(s_stack[i].id);
        const char *nm = (ops != NULL && ops->name != NULL) ? ops->name : "?";
        int n = snprintf(buf + pos, cap - pos, "%s%s%s",
                         (i > 0u) ? " -> " : "",
                         nm,
                         (s_stack[i].is_preempt != 0u) ? "[PREEMPT]" : "");
        if (n < 0 || (size_t)n >= cap - pos) {
            break;
        }
        pos += (size_t)n;
    }
}
