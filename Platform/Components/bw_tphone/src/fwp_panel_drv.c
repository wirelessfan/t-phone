/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : fwp_panel_drv.c
Description : MMIO + GIC IRQ 95 driver for QEMU u560-fwp-panel.
***************************************************************************/

#include "fwp_panel_drv.h"
#include "tphone_keys.h"
#include "bsp_gic.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#define FWP_REG(off) (*(volatile uint32_t *)(uintptr_t)(FWP_PANEL_BASE_ADDR + (off)))

#define R_MAGIC        0x0000u
#define R_WIDTH        0x0004u
#define R_HEIGHT       0x0008u
#define R_STATUS       0x000Cu
#define R_IRQ_CTRL     0x0010u
#define R_KEY_POP      0x0014u
#define R_KEY_PUSH     0x0018u
#define R_DIRTY_X1     0x0020u
#define R_DIRTY_Y1     0x0024u
#define R_DIRTY_X2     0x0028u
#define R_DIRTY_Y2     0x002Cu
#define R_FLUSH_COMMIT 0x0030u
#define R_FLUSH_CNT    0x0034u
#define R_BACKLIGHT    0x0038u
#define R_FB_OFFSET    0x10000u

#define FWP_KEY_QUEUE_LEN 32u

static QueueHandle_t s_key_queue;
static uint8_t s_panel_present;
static uint8_t s_panel_inited;
static volatile uint32_t s_irq_cnt;
static volatile uint32_t s_key_rx_cnt;
static volatile uint32_t s_key_drop_cnt;

static void prvPanelIsr(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t guard = 0u;

    s_irq_cnt++;
    while (guard < 64u) {
        uint32_t raw = FWP_REG(R_KEY_POP);
        fwp_key_event_t ev;

        if (raw == 0xFFFFFFFFu) {
            break;
        }
        ev.keycode = (uint16_t)(raw & 0xFFFFu);
        ev.pressed = (uint8_t)((raw >> 16) & 0xFFu);
        ev.rsv     = 0u;

        if (s_key_queue != NULL) {
            if (xQueueSendFromISR(s_key_queue, &ev, &woken) == pdPASS) {
                s_key_rx_cnt++;
            } else {
                s_key_drop_cnt++;
            }
        }
        guard++;
    }
    portYIELD_FROM_ISR(woken);
}

int fwp_panel_is_present(void)
{
    return (s_panel_present != 0u) ? 1 : 0;
}

int fwp_panel_init(void)
{
    uint32_t magic;
    uint32_t w, h;

    if (s_panel_inited != 0u) {
        return s_panel_present ? 0 : -1;
    }
    s_panel_inited = 1u;

    magic = FWP_REG(R_MAGIC);
    w     = FWP_REG(R_WIDTH);
    h     = FWP_REG(R_HEIGHT);
    if (magic != FWP_PANEL_MAGIC_ID || w != FWP_PANEL_WIDTH || h != FWP_PANEL_HEIGHT) {
        s_panel_present = 0u;
        return -1;
    }

    s_key_queue = xQueueCreate(FWP_KEY_QUEUE_LEN, sizeof(fwp_key_event_t));
    if (s_key_queue == NULL) {
        s_panel_present = 0u;
        return -1;
    }

    /* Drain any stale pre-boot key events. */
    while (FWP_REG(R_KEY_POP) != 0xFFFFFFFFu) {
    }

    bsp_gic_register_handler(FWP_PANEL_IRQ_NUM, prvPanelIsr);
    /* Priority 0xA0 >= FreeRTOS syscall threshold (18 << 3 = 0x90). Level-triggered (0). */
    bsp_gic_set_priority_trigger(FWP_PANEL_IRQ_NUM, 0xA0u, 0u);
    bsp_gic_set_target_cpu0(FWP_PANEL_IRQ_NUM);
    bsp_gic_enable(FWP_PANEL_IRQ_NUM);

    FWP_REG(R_BACKLIGHT) = 100u;
    FWP_REG(R_IRQ_CTRL)  = 1u;

    s_panel_present = 1u;
    return 0;
}

void fwp_panel_flush_rect(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                          const uint16_t *rgb565_pixels)
{
    uint32_t w, h;

    if (s_panel_present == 0u || rgb565_pixels == NULL) {
        return;
    }
    if (x1 >= FWP_PANEL_WIDTH)  x1 = FWP_PANEL_WIDTH - 1u;
    if (x2 >= FWP_PANEL_WIDTH)  x2 = FWP_PANEL_WIDTH - 1u;
    if (y1 >= FWP_PANEL_HEIGHT) y1 = FWP_PANEL_HEIGHT - 1u;
    if (y2 >= FWP_PANEL_HEIGHT) y2 = FWP_PANEL_HEIGHT - 1u;
    if (x2 < x1 || y2 < y1) {
        return;
    }

    w = (uint32_t)(x2 - x1 + 1u);
    h = (uint32_t)(y2 - y1 + 1u);

    if (x1 == 0u && w == FWP_PANEL_WIDTH) {
        uint32_t *dst32 = (uint32_t *)(uintptr_t)(FWP_PANEL_BASE_ADDR + R_FB_OFFSET +
                                                  (uint32_t)y1 * FWP_PANEL_WIDTH * 2u);
        const uint32_t *src32 = (const uint32_t *)rgb565_pixels;
        uint32_t words = (w * h) >> 1;

        if (((uintptr_t)src32 & 3u) == 0u) {
            for (uint32_t i = 0u; i < words; i++) {
                dst32[i] = src32[i];
            }
        } else {
            const uint16_t *src16 = rgb565_pixels;
            for (uint32_t i = 0u; i < words; i++) {
                dst32[i] = (uint32_t)src16[0] | ((uint32_t)src16[1] << 16);
                src16 += 2;
            }
        }
    } else {
        for (uint32_t row = 0u; row < h; row++) {
            uintptr_t dst_addr = (uintptr_t)(FWP_PANEL_BASE_ADDR + R_FB_OFFSET +
                                             ((uint32_t)(y1 + row) * FWP_PANEL_WIDTH + x1) * 2u);
            const uint16_t *src = rgb565_pixels + row * w;
            uint32_t rem = w;

            if ((dst_addr & 3u) != 0u && rem > 0u) {
                *(volatile uint16_t *)dst_addr = *src++;
                dst_addr += 2u;
                rem--;
            }
            if (((uintptr_t)src & 3u) == 0u) {
                uint32_t *dst32 = (uint32_t *)dst_addr;
                const uint32_t *src32 = (const uint32_t *)src;
                uint32_t pairs = rem >> 1;
                for (uint32_t i = 0u; i < pairs; i++) {
                    dst32[i] = src32[i];
                }
                dst_addr += pairs * 4u;
                src += pairs * 2u;
                rem -= pairs * 2u;
            } else {
                uint32_t *dst32 = (uint32_t *)dst_addr;
                uint32_t pairs = rem >> 1;
                for (uint32_t i = 0u; i < pairs; i++) {
                    dst32[i] = (uint32_t)src[0] | ((uint32_t)src[1] << 16);
                    src += 2;
                }
                dst_addr += pairs * 4u;
                rem -= pairs * 2u;
            }
            if (rem > 0u) {
                *(volatile uint16_t *)dst_addr = *src;
            }
        }
    }

    __asm volatile("dsb sy" ::: "memory");
    FWP_REG(R_DIRTY_X1)     = x1;
    FWP_REG(R_DIRTY_Y1)     = y1;
    FWP_REG(R_DIRTY_X2)     = x2;
    FWP_REG(R_DIRTY_Y2)     = y2;
    FWP_REG(R_FLUSH_COMMIT) = 1u;
}

int fwp_panel_pop_key(fwp_key_event_t *out, uint32_t wait_ticks)
{
    if (s_panel_present == 0u || s_key_queue == NULL || out == NULL) {
        return 0;
    }
    return (xQueueReceive(s_key_queue, out, (TickType_t)wait_ticks) == pdPASS) ? 1 : 0;
}

void fwp_panel_push_key(uint16_t keycode, uint8_t pressed)
{
    if (s_panel_present == 0u) {
        return;
    }
    FWP_REG(R_KEY_PUSH) = ((uint32_t)pressed << 16) | (uint32_t)keycode;
}

void fwp_panel_get_stats(fwp_panel_stats_t *out)
{
    uint32_t st;

    if (out == NULL) {
        return;
    }
    out->present      = s_panel_present;
    out->irq_cnt      = s_irq_cnt;
    out->key_rx_cnt   = s_key_rx_cnt;
    out->key_drop_cnt = s_key_drop_cnt;
    if (s_panel_present != 0u) {
        st = FWP_REG(R_STATUS);
        out->host_connected = (uint8_t)((st & 2u) ? 1u : 0u);
        out->offhook        = (uint8_t)((st & 4u) ? 1u : 0u);
        out->flush_cnt      = FWP_REG(R_FLUSH_CNT);
    } else {
        out->host_connected = 0u;
        out->offhook        = 0u;
        out->flush_cnt      = 0u;
    }
}

const char *tphone_key_name(uint16_t keycode)
{
    switch (keycode) {
    case TPHONE_KEY_0: return "0";
    case TPHONE_KEY_1: return "1";
    case TPHONE_KEY_2: return "2";
    case TPHONE_KEY_3: return "3";
    case TPHONE_KEY_4: return "4";
    case TPHONE_KEY_5: return "5";
    case TPHONE_KEY_6: return "6";
    case TPHONE_KEY_7: return "7";
    case TPHONE_KEY_8: return "8";
    case TPHONE_KEY_9: return "9";
    case TPHONE_KEY_STAR: return "*";
    case TPHONE_KEY_HASH: return "#";
    case TPHONE_KEY_UP: return "UP";
    case TPHONE_KEY_DOWN: return "DOWN";
    case TPHONE_KEY_LEFT: return "LEFT";
    case TPHONE_KEY_RIGHT: return "RIGHT";
    case TPHONE_KEY_OK: return "OK";
    case TPHONE_KEY_LSK: return "LSK";
    case TPHONE_KEY_RSK: return "RSK";
    case TPHONE_KEY_BACK: return "BACK";
    case TPHONE_KEY_CALL: return "CALL";
    case TPHONE_KEY_HANGUP: return "HANGUP";
    case TPHONE_KEY_HANDSFREE: return "HANDSFREE";
    case TPHONE_KEY_MUTE: return "MUTE";
    case TPHONE_KEY_VOL_UP: return "VOL+";
    case TPHONE_KEY_VOL_DN: return "VOL-";
    case TPHONE_KEY_SOS: return "SOS";
    case TPHONE_KEY_M1: return "M1";
    case TPHONE_KEY_M2: return "M2";
    case TPHONE_KEY_M3: return "M3";
    case TPHONE_KEY_WIFI_ON: return "WIFI_ON";
    case TPHONE_KEY_WIFI_OFF: return "WIFI_OFF";
    case TPHONE_KEY_HOOK: return "HOOK";
    case TPHONE_KEY_SIM_INCOMING: return "SIM_INCOMING";
    case TPHONE_KEY_SIM_SMS_RX: return "SIM_SMS_RX";
    default: return "KEY";
    }
}
