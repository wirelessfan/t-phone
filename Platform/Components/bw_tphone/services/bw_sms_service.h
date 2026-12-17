/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_sms_service.h
Description : SMS PDU codec and LittleFS Inbox/Outbox service for U560 T-Phone.
***************************************************************************/
#ifndef BW_SMS_SERVICE_H
#define BW_SMS_SERVICE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BW_SMS_MAX_BOX_ENTRIES 40u
#define BW_SMS_PEER_MAX        24u
#define BW_SMS_TEXT_MAX        256u

typedef enum {
    BW_SMS_BOX_INBOX = 0,
    BW_SMS_BOX_OUTBOX = 1
} bw_sms_box_t;

typedef struct {
    uint32_t id;
    uint8_t  box;
    uint8_t  read_flag;
    uint8_t  encoding; /* 0 = GSM-7, 1 = UCS-2 */
    uint8_t  rsv;
    uint32_t timestamp_s;
    char     peer[BW_SMS_PEER_MAX];
    char     text[BW_SMS_TEXT_MAX];
} bw_sms_record_t;

void     bw_sms_init(void);
uint32_t bw_sms_count(bw_sms_box_t box);
uint32_t bw_sms_unread_count(void);
int      bw_sms_get(bw_sms_box_t box, uint32_t idx, bw_sms_record_t *out);
int      bw_sms_get_by_id(bw_sms_box_t box, uint32_t id, bw_sms_record_t *out);
void     bw_sms_mark_read(uint32_t id);
int      bw_sms_delete(bw_sms_box_t box, uint32_t id);

uint32_t bw_sms_send(const char *to, const char *utf8_text);
uint32_t bw_sms_inject_rx(const char *from, const char *utf8_text);
uint32_t bw_sms_inject_rx_pdu(const char *pdu_hex);

/* Pure-C GSM-7 / UCS-2 PDU primitives extracted from mifi_cgi_sms.c */
int bw_sms_needs_ucs2(const char *utf8);
int bw_sms_encode_submit_pdu(const char *to, const char *utf8_text,
                             char *pdu_hex_out, size_t pdu_hex_cap, int *tpdu_len_out);
int bw_sms_decode_deliver_pdu(const char *pdu_hex, char *from_out, size_t from_cap,
                              char *utf8_out, size_t utf8_cap, uint32_t *utc_out);

#ifdef __cplusplus
}
#endif

#endif /* BW_SMS_SERVICE_H */
