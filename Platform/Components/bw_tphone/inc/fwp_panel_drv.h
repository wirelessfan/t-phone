/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : fwp_panel_drv.h
Description : Driver for QEMU u560-fwp-panel (240x320 RGB565 LCD + key FIFO).
***************************************************************************/
#ifndef FWP_PANEL_DRV_H
#define FWP_PANEL_DRV_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FWP_PANEL_BASE_ADDR   0x64000000u
#define FWP_PANEL_IRQ_NUM     95u
#define FWP_PANEL_MAGIC_ID    0x46575031u /* "FWP1" */
#define FWP_PANEL_WIDTH       240u
#define FWP_PANEL_HEIGHT      320u

typedef struct {
    uint16_t keycode;
    uint8_t  pressed;
    uint8_t  rsv;
} fwp_key_event_t;

typedef struct {
    uint8_t  present;
    uint8_t  host_connected;
    uint8_t  offhook;
    uint8_t  rsv;
    uint32_t flush_cnt;
    uint32_t irq_cnt;
    uint32_t key_rx_cnt;
    uint32_t key_drop_cnt;
} fwp_panel_stats_t;

int  fwp_panel_init(void);
int  fwp_panel_is_present(void);
void fwp_panel_flush_rect(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2,
                          const uint16_t *rgb565_pixels);
int  fwp_panel_pop_key(fwp_key_event_t *out, uint32_t wait_ticks);
void fwp_panel_push_key(uint16_t keycode, uint8_t pressed);
void fwp_panel_get_stats(fwp_panel_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* FWP_PANEL_DRV_H */
