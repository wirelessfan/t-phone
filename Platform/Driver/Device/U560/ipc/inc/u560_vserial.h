/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_vserial.h
Description : Virtual serial channels for interprocessor communication.
History:
***************************************************************************/

#ifndef U560_VSERIAL_H
#define U560_VSERIAL_H

#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

#define U560_VSERIAL_MAX_LINES  3
#define U560_VSERIAL_LINE_AT    0
#define U560_VSERIAL_LINE_AUX   1
#define U560_VSERIAL_LINE_SYS   2
//#define U560_VSERIAL_LINE_AT2   3
#define U560_VSERIAL_LINE_NV    U560_VSERIAL_LINE_AUX

typedef struct
{
    uintptr_t ctrl_base;
    uintptr_t shm_base;
    size_t shm_size;
    uint32_t buf_size;
    uint32_t rx_int_mask;
    uint32_t tx_int_mask;
    uint32_t tx_write;
    uint32_t tx_read;
    uint32_t rx_write;
    uint32_t rx_read;
    uint32_t ctrl_magic;
    uint32_t ctrl_frirq_cnt;
    uint32_t ctrl_write_times;
    uint32_t ctrl_bkirq_cnt;
    uint32_t local_rx_irqs;
    uint32_t local_tx_irqs;
    uint32_t local_rx_bytes;
    uint32_t local_tx_bytes;
    uint32_t read_timeouts;
    uint32_t write_timeouts;
    uint32_t rx_pending;
    uint32_t tx_room;
    uint8_t tx_mode;
    int initialized;
} u560_vserial_diag_t;

typedef BaseType_t (*u560_vserial_rx_notify_t)(int line_id, void *arg);

const char *u560_vserial_line_name(int line_id);
int u560_vserial_init_default(void);
int u560_vserial_lock(int line_id, uint32_t timeout_ms);
void u560_vserial_unlock(int line_id);
int u560_vserial_write(int line_id, const void *buf, size_t len, uint32_t timeout_ms);
/* Publish one complete frame or nothing. Safe for tickless/IRQ-masked paths. */
int u560_vserial_write_frame(int line_id, const void *buf, size_t len);
void u560_vserial_kick_tx(int line_id);
int u560_vserial_read(int line_id, void *buf, size_t len, uint32_t timeout_ms);
void u560_vserial_flush_rx(int line_id);
/* Drop unconsumed TX bytes (tx_write := tx_read); recovery for a stalled TX ring. */
void u560_vserial_flush_tx(int line_id);
int u560_vserial_register_rx_notify(int line_id, u560_vserial_rx_notify_t notify, void *arg);
int u560_vserial_tap_seek_tail(int line_id, uint32_t *cursor);
int u560_vserial_tap_read(int line_id, uint32_t *cursor, void *buf, size_t len);
int u560_vserial_get_diag(int line_id, u560_vserial_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* U560_VSERIAL_H */
