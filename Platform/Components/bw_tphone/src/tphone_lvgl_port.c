/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_lvgl_port.c
Description : LVGL 8.3.11 FreeRTOS port + keypad adapter for QEMU u560-fwp-panel.
***************************************************************************/

#include "tphone_app.h"
#include "tphone_keys.h"
#include "fwp_panel_drv.h"
#include "tphone_eventbus.h"
#include "tphone_ui_shell.h"
#include "lvgl.h"
#include "basic_io.h"

#include "FreeRTOS.h"
#include "task.h"

#define TPHONE_TASK_STACK_BYTES  8192u
#define TPHONE_TASK_PRIORITY     (tskIDLE_PRIORITY + 4u)
#define TPHONE_DRAW_BUF_ROWS     320u

static lv_disp_draw_buf_t s_draw_buf;
static lv_color_t s_buf1[FWP_PANEL_WIDTH * TPHONE_DRAW_BUF_ROWS];
static lv_disp_drv_t s_disp_drv;
static lv_indev_drv_t s_indev_drv;
static lv_group_t *s_keypad_grp;
static uint8_t s_started;

static void prvDispFlushCb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    fwp_panel_flush_rect((uint16_t)area->x1, (uint16_t)area->y1,
                         (uint16_t)area->x2, (uint16_t)area->y2,
                         (const uint16_t *)color_p);
    lv_disp_flush_ready(drv);
}

static void prvKeypadReadCb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    fwp_key_event_t ev;

    (void)drv;
    while (fwp_panel_pop_key(&ev, 0u) != 0) {
        tphone_ui_shell_on_key(ev.keycode, ev.pressed);
    }

    data->key   = 0u;
    data->state = LV_INDEV_STATE_RELEASED;
}

static void prvTphoneUiTask(void *arg)
{
    TickType_t last_tick;
    uint32_t sec_accum_ms = 0u;
    uint32_t uptime_secs = 0u;
    lv_indev_t *indev;

    (void)arg;
    /* NOTE: Intentionally do NOT call vPortTaskUsesFPU() to preserve zero-FPU/NEON isolation. */
    if (fwp_panel_init() != 0) {
        io_printf("[tphone] virtual panel not detected at 0x%08x, UI suspended\r\n",
                  (unsigned)FWP_PANEL_BASE_ADDR);
        vTaskDelete(NULL);
        return;
    }

    io_printf("[tphone] virtual panel ready (240x320 RGB565, GIC IRQ %u)\r\n",
              (unsigned)FWP_PANEL_IRQ_NUM);

    lv_init();
    lv_disp_draw_buf_init(&s_draw_buf, s_buf1, NULL,
                          FWP_PANEL_WIDTH * TPHONE_DRAW_BUF_ROWS);

    lv_disp_drv_init(&s_disp_drv);
    s_disp_drv.hor_res  = FWP_PANEL_WIDTH;
    s_disp_drv.ver_res  = FWP_PANEL_HEIGHT;
    s_disp_drv.flush_cb = prvDispFlushCb;
    s_disp_drv.draw_buf = &s_draw_buf;
    lv_disp_drv_register(&s_disp_drv);

    s_keypad_grp = lv_group_create();
    lv_group_set_default(s_keypad_grp);

    lv_indev_drv_init(&s_indev_drv);
    s_indev_drv.type    = LV_INDEV_TYPE_KEYPAD;
    s_indev_drv.read_cb = prvKeypadReadCb;
    indev = lv_indev_drv_register(&s_indev_drv);
    lv_indev_set_group(indev, s_keypad_grp);

    tphone_ui_shell_init(s_keypad_grp);
    lv_timer_handler();

    last_tick = xTaskGetTickCount();

    for (;;) {
        fwp_key_event_t ev;
        TickType_t now;
        uint32_t elapsed_ms;

        if (fwp_panel_pop_key(&ev, pdMS_TO_TICKS(16u)) != 0) {
            tphone_ui_shell_on_key(ev.keycode, ev.pressed);
            while (fwp_panel_pop_key(&ev, 0u) != 0) {
                tphone_ui_shell_on_key(ev.keycode, ev.pressed);
            }
        }

        now = xTaskGetTickCount();
        elapsed_ms = (uint32_t)((now - last_tick) * portTICK_PERIOD_MS);
        last_tick = now;

        if (elapsed_ms > 0u) {
            lv_tick_inc(elapsed_ms);
            sec_accum_ms += elapsed_ms;
            while (sec_accum_ms >= 1000u) {
                sec_accum_ms -= 1000u;
                uptime_secs++;
                tphone_ui_shell_tick_1s(uptime_secs);
            }
        }
        (void)tphone_eventbus_dispatch_pending();
        lv_timer_handler();
        if (tphone_eventbus_dispatch_pending() > 0) {
            lv_timer_handler();
        }
    }
}

void tphone_app_inject_key(uint16_t keycode, uint8_t pressed)
{
    fwp_panel_push_key(keycode, pressed);
}

void tphone_app_inject_dial(const char *digits)
{
    if (digits == NULL) {
        return;
    }
    for (size_t i = 0u; digits[i] != '\0'; i++) {
        uint16_t code = (uint16_t)(uint8_t)digits[i];
        fwp_panel_push_key(code, 1u);
        fwp_panel_push_key(code, 0u);
    }
}

void tphone_app_start(void)
{
    if (s_started != 0u) {
        return;
    }
    s_started = 1u;
    tphone_cli_register();

    if (xTaskCreate(prvTphoneUiTask, "tphone_ui",
                    TPHONE_TASK_STACK_BYTES / sizeof(StackType_t),
                    NULL, TPHONE_TASK_PRIORITY, NULL) != pdPASS) {
        io_printf("[tphone] failed to create tphone_ui task\r\n");
    }
}
