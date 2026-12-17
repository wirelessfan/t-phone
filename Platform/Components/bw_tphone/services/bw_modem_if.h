/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_modem_if.h
Description : U560 T-Phone Modem/IMS/Voice abstraction (mdm_chan + mdm_voice + at_broker).
***************************************************************************/
#ifndef BW_MODEM_IF_H
#define BW_MODEM_IF_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BW_IMS_IPC_MAGIC         0x494D5331u /* "IMS1" */

#define BW_IMS_MSG_REG_QUERY     1u
#define BW_IMS_MSG_CALL_DIAL     2u
#define BW_IMS_MSG_CALL_ANSWER   3u
#define BW_IMS_MSG_CALL_HANGUP   4u
#define BW_IMS_MSG_CALL_DTMF     5u
#define BW_IMS_MSG_CALL_SIM_MT   6u
#define BW_IMS_MSG_SMS_SIM_MT    7u

#define BW_IMS_IND_REG           0x81u
#define BW_IMS_IND_CALL_STATE    0x82u
#define BW_IMS_IND_DTMF_ACK      0x85u
#define BW_IMS_IND_SMS_MT        0x87u

#define BW_IMS_CALL_IDLE         0u
#define BW_IMS_CALL_ALERTING     1u
#define BW_IMS_CALL_ACTIVE       2u
#define BW_IMS_CALL_INCOMING     3u

typedef struct {
    uint32_t magic;
    uint16_t type;
    uint16_t status;
    uint32_t call_id;
    uint32_t arg_u32;
    char     text[48];
} bw_ims_ipc_msg_t;

_Static_assert(sizeof(bw_ims_ipc_msg_t) == 64u, "bw_ims_ipc_msg_t must be 64 bytes");

typedef struct {
    uint8_t  sim_ready;
    uint8_t  ims_reg;
    uint8_t  rat_act;       /* 12 = 5G NR, 7 = LTE, 0 = none */
    uint8_t  csq;           /* 0..31, 99 = unknown */
    uint8_t  signal_bars;   /* 0..5 */
    uint8_t  mdm_chan_ready;
    uint8_t  voice_ready;
    uint8_t  voice_active;
    uint8_t  codec;         /* 0 = AMR-NB, 1 = AMR-WB */
    uint8_t  rtc_valid;
    uint16_t rtc_year;
    uint8_t  rtc_mon;
    uint8_t  rtc_day;
    uint8_t  rtc_hour;
    uint8_t  rtc_min;
    uint8_t  rtc_sec;
    uint8_t  rsv;
    char     operator_name[32];
    char     last_dtmf[16];
    uint32_t ims_tx_cnt;
    uint32_t ims_rx_cnt;
    uint32_t at_urc_cnt;
    uint32_t sms_at_ok_cnt;
    uint32_t voice_ul_cnt;
    uint32_t voice_dl_cnt;
} bw_modem_status_t;

void bw_modem_if_init(void);
void bw_modem_get_status(bw_modem_status_t *out);
void bw_modem_tick_1s(void);
void bw_modem_process_pending_ims(void);

int  bw_modem_ims_dial(const char *number, uint8_t is_sos);
int  bw_modem_ims_answer(void);
int  bw_modem_ims_hangup(void);
int  bw_modem_ims_dtmf(char digit);
int  bw_modem_ims_trigger_sim_mt(const char *number);
int  bw_modem_sms_submit_pdu(int tpdu_len, const char *pdu_hex);

#ifdef __cplusplus
}
#endif

#endif /* BW_MODEM_IF_H */
