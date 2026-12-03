/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap2syscore_comm.h
Description : Communication between the AP and system core.
History:
***************************************************************************/

#ifndef AP2SYSCORE_COMM_H
#define AP2SYSCORE_COMM_H

#include <stddef.h>
#include <stdint.h>
#include "u560_sleep_flags.h"

/*
 * AP-to-CP wake-ahead installs a hook on the shared AP->CP doorbell path and,
 * while PS sits in WHILE_WFI, sets U560_ICC_A7M3_WAKE_PS_BIT so CM3 can bring
 * the PS core back.  It is off by default and switched on at runtime by the
 * "cpdslp en" CLI command.  Define this macro to 0 to compile the path out
 * entirely for a comparison build.
 */
#ifndef U560_AP2CP_WAKE_PS_ENABLE
#define U560_AP2CP_WAKE_PS_ENABLE 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* U560 A7 <-> SYS(CM3) SYS-vserial message protocol. */
#define BW_M3A7_MSG_MAGIC 0x3741334dU

enum bw_m3a7_msg_type
{
    BW_M3A7_MSG_PING              = 0x0001u,
    BW_M3A7_MSG_PONG              = 0x0002u,
    BW_M3A7_MSG_POWER_CTRL        = 0x0010u,
    BW_M3A7_MSG_SLEEP_CTRL        = 0x0011u,
    BW_M3A7_MSG_VOLTAGE_CTRL      = 0x0012u,
    BW_M3A7_MSG_CP_RESET          = 0x0013u,
    BW_M3A7_MSG_WAKE_PS           = 0x0014u,
    BW_M3A7_MSG_BATTERY_STATE     = 0x0020u,
    BW_M3A7_MSG_POWERKEY_EVENT    = 0x0021u,
    BW_M3A7_MSG_CHARGER_STATE     = 0x0022u,
    BW_M3A7_MSG_PWROFF_RESET_CTRL = 0x0023u,
    BW_M3A7_MSG_BATTERY_NTC_STATE = 0x0024u,
    BW_M3A7_MSG_ACK               = 0x0080u,
};

/* SLEEP_CTRL para1 is split into two 16-bit fields on the wire. */
enum bw_m3a7_sleep_subcmd
{
    BW_M3A7_SLEEP_SUBCMD_DEEP      = 0u,
    BW_M3A7_SLEEP_SUBCMD_LIGHT     = 1u,
};

#define BW_M3A7_SLEEP_SEQ_PACK(sub_cmd, seqno) \
    ((((uint32_t)(sub_cmd) & 0xffffu) << 16) | ((uint32_t)(seqno) & 0xffffu))
#define BW_M3A7_SLEEP_SEQ_SUBCMD(seq_word) \
    ((uint16_t)(((uint32_t)(seq_word) >> 16) & 0xffffu))
#define BW_M3A7_SLEEP_SEQ_NO(seq_word) \
    ((uint16_t)((uint32_t)(seq_word) & 0xffffu))

enum bw_m3a7_ack_status
{
    BW_M3A7_ACK_OK                 = 0u,
    BW_M3A7_ACK_INVALID            = 1u,
    BW_M3A7_ACK_BUSY               = 2u,
};

typedef struct bw_m3a7_msg_hdr
{
    uint32_t magic;
    uint16_t type;
    uint16_t len;
} bw_m3a7_msg_hdr_t;

typedef struct bw_m3a7_msg_3u32
{
    uint32_t para0;
    uint32_t para1;
    uint32_t para2;
} bw_m3a7_msg_3u32_t;

/* Little-endian layout of SLEEP_CTRL.para1: seqno in bits 15:0 and
 * sub_cmd in bits 31:16. */
typedef struct bw_m3a7_sleep_seq
{
    uint16_t seqno;
    uint16_t sub_cmd;
} bw_m3a7_sleep_seq_t;

typedef struct bw_m3a7_msg_ack
{
    uint16_t req_type;
    uint16_t status;
    uint32_t seq;
    uint32_t detail;
} bw_m3a7_msg_ack_t;

enum
{
    BW_M3A7_POWERKEY_SHORT = 1u,
    BW_M3A7_POWERKEY_LONG  = 2u,
};

enum
{
    CHARGER_OFF = 0u,
    CHARGER_ON  = 1u,
    CHARGER_MAX = 3u,
};

enum
{
    RESET_NORMAL  = 0u,
    SYS_POWER_OFF = 1u,
    RESET_CHARGER = 2u,
    RESET_DL_MODE = 3u,

    PWR_OFF_MAX   = 4u,
};

typedef enum pwr_on_type
{
    PWRKEY_ON   = 0,
    PWR_RESET   = PWRKEY_ON,
    PWR_CHARGER = 1,
    PWR_ON_MAX  = 3,
} pwr_on_type;

typedef void (*ap2syscore_comm_rx_handler_t)(uint16_t msg_id,
                                              const void *payload,
                                              uint16_t len,
                                              void *ctx);

typedef enum
{
    AP2SYSCORE_COMM_CLIENT_SLEEP = 0,
    AP2SYSCORE_COMM_CLIENT_POWER,
    AP2SYSCORE_COMM_CLIENT_SD,
    AP2SYSCORE_COMM_CLIENT_MAX,
} ap2syscore_comm_client_id_t;

typedef struct
{
    uint32_t tx_write;
    uint32_t tx_read;
    uint32_t rx_write;
    uint32_t rx_read;
    uint32_t ctrl_magic;
    int ready;
} ap2syscore_comm_diag_t;

/* Set up this transport once after SYS vserial is available. */
int ap2syscore_comm_init(void);

/* Recheck the shared SYS-vserial control block after a CA7 warm wake. */
void ap2syscore_comm_reinit(void);
int ap2syscore_comm_is_ready(void);

/* A client owns one callback and subscribes only to the messages it needs.
 * Callbacks run in ap2syscore_rx_task; payload is valid only for that call and
 * callbacks must not block. A message dispatch uses a client bitmap, so more
 * than one registered client can receive the same message. */
int ap2syscore_comm_register_client(ap2syscore_comm_client_id_t client_id,
                                    ap2syscore_comm_rx_handler_t handler,
                                    void *ctx);
int ap2syscore_comm_unregister_client(ap2syscore_comm_client_id_t client_id);
int ap2syscore_comm_subscribe(ap2syscore_comm_client_id_t client_id,
                               uint16_t msg_id);
int ap2syscore_comm_unsubscribe(ap2syscore_comm_client_id_t client_id,
                                 uint16_t msg_id);

/* Task-context writes. write_msg_wait must not be called from an RX callback. */
int ap2syscore_comm_write_msg(uint16_t msg_id, const void *payload, uint16_t len);
int ap2syscore_comm_write_msg_wait(uint16_t msg_id,
                                    const void *payload,
                                    uint16_t len,
                                    uint32_t timeout_ms);
int ap2syscore_comm_write_msg_3u32(uint16_t msg_id,
                                    uint32_t para0,
                                    uint32_t para1,
                                    uint32_t para2);

/* Incoming SYS frames are parsed and dispatched only by ap2syscore_rx_task. */
int ap2syscore_comm_ping(uint32_t value,
                         uint32_t timeout_ms,
                         uint32_t *reply_value_out,
                         uint32_t *reply_seq_out);

/* Runtime wake-ahead switch, default off; turned on by "cpdslp en".
 * Callable before ap2syscore_comm_init(): the flag survives init. */
void ap2syscore_comm_set_wake_ps_enabled(int enabled);
int ap2syscore_comm_get_wake_ps_enabled(void);

/* Optional AP-side PS wake-ahead path.  Only armed when the runtime switch
 * above is on; otherwise both entry points are no-ops. */
int ap2syscore_comm_request_ps_wake(void);
void ap2syscore_comm_notify_ps_wake(uintptr_t irq_tx_base,
                                    uint32_t set_offset,
                                    uint32_t mask,
                                    void *ctx);

void ap2syscore_comm_get_diag(ap2syscore_comm_diag_t *diag);

#ifdef __cplusplus
}
#endif

#endif /* AP2SYSCORE_COMM_H */
