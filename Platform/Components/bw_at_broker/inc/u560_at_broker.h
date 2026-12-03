/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_at_broker.h
Description : Modem AT command sessions and unsolicited response handling.
History:
***************************************************************************/

#ifndef U560_AT_BROKER_H
#define U560_AT_BROKER_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>  // 包含stdbool.h以使用bool类型

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t magic[4];       // 魔术字节 (0x9f, 0x9f, 0x9f, 0x9f)
    uint8_t link_id;        // 链接 ID
    uint8_t reserved;        // 保留字节
    uint16_t data_len;      // 数据长度
} MuxHeader;

/* Host command capacity, including the NUL terminator. */
#define U560_AT_BROKER_COMMAND_SIZE     512U
#define U560_AT_BROKER_WAIT_FOREVER_MS  0xFFFFFFFFu

/* AT broker return codes */
typedef enum {
    U560_AT_BROKER_SUCCESS = 0,          /* Operation successful */
    U560_AT_BROKER_ERROR_INVALID_PARAM = -1,  /* Invalid parameters */
    U560_AT_BROKER_ERROR_QUEUE_FULL = -2,    /* Queue is full */
    U560_AT_BROKER_ERROR_TIMEOUT = -3,       /* Operation timeout */
    U560_AT_BROKER_ERROR_SERIAL = -4,        /* Serial port error */
    U560_AT_BROKER_ERROR_NOT_INITIALIZED = -5, /* Broker not initialized */
    U560_AT_BROKER_ERROR_MEMORY = -6,        /* Memory allocation error */
    U560_AT_BROKER_ERROR_MODEM_UNAVAILABLE = -7, /* Modem unavailable after CP crash */
} u560_at_broker_result_t;

typedef void (*u560_at_broker_urc_handler_t)(int line_id, const char *line, void *arg);

u560_at_broker_result_t u560_at_broker_init(void);
int u560_is_at_broker_init(void);
u560_at_broker_result_t u560_at_broker_session_begin(uint32_t timeout_ms);
void u560_at_broker_session_end(void);
void u560_at_broker_set_urc_handler(u560_at_broker_urc_handler_t handler, void *arg);
u560_at_broker_result_t u560_at_broker_flush_rx(int line_id);
u560_at_broker_result_t u560_at_broker_send_wait(int line_id,
                                                 const char *cmd,
                                                 uint32_t timeout_ms,
                                                 uint32_t idle_ms,
                                                 char *rxbuf,
                                                 size_t rxbuf_size);

/* Two-step PDU send: sends AT+CMGS=<pdu_len>, waits for '>', then PDU+Ctrl-Z.
 * Suspends the broker task for the duration to own the serial port. */
u560_at_broker_result_t u560_at_broker_cmgs(int line_id,
                                            int pdu_len,
                                            const char *pdu_hex,
                                            uint32_t send_timeout_ms,
                                            char *rxbuf,
                                            size_t rxbuf_size);

/* Two-step PDU write to SIM: sends AT+CMGW=<pdu_len>,<stat>, waits for '>',
 * then PDU+Ctrl-Z.  stat: 0=new(MT unread), 1=read(MT read).
 * Suspends the broker task for the duration to own the serial port.
 * Returns U560_AT_BROKER_SUCCESS on success. */
u560_at_broker_result_t u560_at_broker_cmgw(int line_id,
                                            int pdu_len,
                                            const char *pdu_hex,
                                            int stat,
                                            uint32_t send_timeout_ms,
                                            char *rxbuf,
                                            size_t rxbuf_size);

/* Modem availability state shared with the cellular manager.
 * 0 = unknown/not initialized, 1 = ready, 2 = unavailable (CP crashed).
 * The broker owns this state so it keeps working when the cellular manager
 * component is disabled. */
void u560_at_broker_set_modem_available(uint8_t available);
uint8_t u560_at_broker_get_modem_available(void);

/* Extract the first quoted IP address from an AT+CGPADDR response
 * ("+CGPADDR: <cid>,\"<ip>\""). Returns 0 and copies the IP to out on success. */
int u560_broker_at_extract_cgpaddr(const char *resp, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* U560_AT_BROKER_H */
