/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_apdiag_bridge.h
Description : AP diagnostic message forwarding over AMP.
History:
***************************************************************************/

#ifndef U560_APDIAG_BRIDGE_H
#define U560_APDIAG_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

/*
 * Shared APDiag payload ABI. Keep these values synchronized with CP's
 * apdiag_abi.h. The window is reserved by the AP linker scripts and mapped
 * non-cacheable on CA7.
 */
#define U560_APDIAG_PAYLOAD_MAGIC       0x47445041U
#define U560_APDIAG_PAYLOAD_VERSION     2U
#define U560_APDIAG_PAYLOAD_TOTAL_SIZE  0x00080000U
#define U560_APDIAG_DIRECTION_SIZE      0x00040000U
#define U560_APDIAG_HEADER_SIZE         0x00001000U
#define U560_APDIAG_REQ_OFFSET          0x00001000U
#define U560_APDIAG_REQ_SIZE            0x0003f000U
#define U560_APDIAG_RESP_OFFSET         0x00040000U
#define U560_APDIAG_RESP_SIZE           0x00040000U
#define U560_APDIAG_MAX_PACKET          0x00020000U

#define U560_APDIAG_REQ_FREE            0U
#define U560_APDIAG_REQ_READY           1U
#define U560_APDIAG_REQ_CP_OWNED        2U
#define U560_APDIAG_OP_PACKET           1U

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t header_len;
    uint32_t total_size;
    uint32_t req_offset;
    uint32_t req_size;
    uint32_t resp_offset;
    uint32_t resp_size;
    uint32_t reserved0;
    volatile uint32_t req_state;
    volatile uint32_t req_seq;
    uint32_t reserved[6];
} __attribute__((packed)) u560_apdiag_payload_header_t;

_Static_assert(sizeof(u560_apdiag_payload_header_t) == 0x40U,
               "APDiag payload header ABI must remain compatible with CP");

typedef void (*u560_apdiag_response_callback_t)(const void *packet,
                                                 size_t packet_len,
                                                 uint32_t seq,
                                                 uint32_t status,
                                                 void *ctx);

/* Initializes the AP endpoint. The CP endpoint owns initial shared-header setup. */
int u560_apdiag_bridge_init(void);
int u560_apdiag_bridge_is_ready(void);
void u560_apdiag_bridge_register_response_callback(u560_apdiag_response_callback_t cb,
                                                    void *ctx);

/* Task-context only. packet is copied into the AP->CP shared request window. */
int u560_apdiag_bridge_send(const void *packet, size_t packet_len, uint32_t *seq_out);

/*
 * Stop waiting for one response, for example when USB disconnects.  This
 * does not change req_state: CP retains ownership of an already submitted
 * shared request until it completes it.
 */
void u560_apdiag_bridge_cancel_response(uint32_t seq);

/* ISR-safe counterpart used by USB disconnect handling. */
void u560_apdiag_bridge_cancel_response_from_isr(uint32_t seq);

#endif /* U560_APDIAG_BRIDGE_H */
