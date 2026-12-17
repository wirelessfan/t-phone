/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_modem_if.c
Description : U560 T-Phone Modem/IMS/Voice abstraction (mdm_chan + mdm_voice + at_broker).
***************************************************************************/

#include "bw_modem_if.h"
#include "bw_call_service.h"
#include "bw_sms_service.h"
#include "tphone_eventbus.h"

#include "bw_mdm_chan.h"
#include "u560_at_broker.h"
#include "basic_io.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BW_MODEM_TASK_STACK_BYTES  4096u
#define BW_MODEM_TASK_PRIO         (tskIDLE_PRIORITY + 2u)
#define BW_MODEM_IMS_QUEUE_LEN     16u
#define BW_MODEM_SMS_QUEUE_LEN     4u

typedef struct {
    int  tpdu_len;
    char pdu_hex[520];
} bw_sms_tx_req_t;

static bw_modem_status_t s_st;
static QueueHandle_t s_ims_rx_q;
static QueueHandle_t s_sms_tx_q;
static uint8_t s_inited;
static uint32_t s_active_call_id;
static uint16_t s_voice_seq;

static void prvMapOperator(const char *raw, char *out, size_t cap)
{
    if (strcmp(raw, "CMCC") == 0) {
        snprintf(out, cap, "\xe4\xb8\xad\xe5\x9b\xbd\xe7\xa7\xbb\xe5\x8a\xa8"); /* 中国移动 */
    } else if (strcmp(raw, "CUCC") == 0) {
        snprintf(out, cap, "\xe4\xb8\xad\xe5\x9b\xbd\xe8\x81\x94\xe9\x80\x9a"); /* 中国联通 */
    } else if (strcmp(raw, "CTCC") == 0) {
        snprintf(out, cap, "\xe4\xb8\xad\xe5\x9b\xbd\xe7\x94\xb5\xe4\xbf\xa1"); /* 中国电信 */
    } else {
        snprintf(out, cap, "%s", raw[0] ? raw : "\xe4\xb8\xad\xe5\x9b\xbd\xe7\xa7\xbb\xe5\x8a\xa8");
    }
}

static uint8_t prvCsqToBars(uint8_t csq)
{
    if (csq == 99u || csq == 0u) return 0u;
    if (csq >= 24u) return 5u;
    if (csq >= 18u) return 4u;
    if (csq >= 12u) return 3u;
    if (csq >= 7u)  return 2u;
    return 1u;
}

static void prvParseAtResponses(const char *cmd, const char *rx)
{
    if (rx == NULL || rx[0] == '\0') {
        return;
    }

    if (strncmp(cmd, "AT+CPIN?", 8) == 0) {
        if (strstr(rx, "READY") != NULL) {
            s_st.sim_ready = 1u;
        }
    } else if (strncmp(cmd, "AT+COPS?", 8) == 0) {
        const char *q1 = strchr(rx, '"');
        if (q1 != NULL) {
            const char *q2 = strchr(q1 + 1, '"');
            if (q2 != NULL && q2 > q1 + 1) {
                char op[32];
                size_t len = (size_t)(q2 - (q1 + 1));
                if (len >= sizeof(op)) len = sizeof(op) - 1u;
                memcpy(op, q1 + 1, len);
                op[len] = '\0';
                prvMapOperator(op, s_st.operator_name, sizeof(s_st.operator_name));
                if (q2[1] == ',') {
                    s_st.rat_act = (uint8_t)strtoul(q2 + 2, NULL, 10);
                }
            }
        }
    } else if (strncmp(cmd, "AT+CSQ", 6) == 0) {
        const char *p = strstr(rx, "+CSQ:");
        if (p != NULL) {
            unsigned csq = (unsigned)strtoul(p + 5, NULL, 10);
            if (csq > 99u) csq = 99u;
            s_st.csq = (uint8_t)csq;
            s_st.signal_bars = prvCsqToBars(s_st.csq);
        }
    } else if (strncmp(cmd, "AT+CIREG?", 9) == 0) {
        if (strstr(rx, "+CIREG: 0,1") != NULL || strstr(rx, "+CIREG: 1,1") != NULL) {
            s_st.ims_reg = 1u;
        }
    } else if (strncmp(cmd, "AT+CCLK?", 8) == 0) {
        const char *p = strstr(rx, "+CCLK:");
        const char *q = (p != NULL) ? strchr(p, '"') : NULL;
        if (q != NULL) {
            int yy = 26, mm = 12, dd = 17, hh = 19, mi = 30, ss = 0;
            if (sscanf(q + 1, "%d/%d/%d,%d:%d:%d", &yy, &mm, &dd, &hh, &mi, &ss) == 6) {
                taskENTER_CRITICAL();
                s_st.rtc_year  = (uint16_t)(2000 + (yy % 100));
                s_st.rtc_mon   = (uint8_t)mm;
                s_st.rtc_day   = (uint8_t)dd;
                s_st.rtc_hour  = (uint8_t)hh;
                s_st.rtc_min   = (uint8_t)mi;
                s_st.rtc_sec   = (uint8_t)ss;
                s_st.rtc_valid = 1u;
                taskEXIT_CRITICAL();
            }
        }
    }
}

/* Executed in cp_rx task context: must be strictly non-blocking. */
static void prvImsRxCb(const void *data, uint16_t len, uint32_t flags, void *user)
{
    bw_ims_ipc_msg_t msg;

    (void)flags;
    (void)user;
    if (data == NULL || len < sizeof(msg)) {
        return;
    }
    memcpy(&msg, data, sizeof(msg));
    if (msg.magic != BW_IMS_IPC_MAGIC) {
        return;
    }

    s_st.ims_rx_cnt++;
    if (s_ims_rx_q != NULL) {
        (void)xQueueSend(s_ims_rx_q, &msg, 0u);
    }
    (void)tphone_eventbus_post(TPHONE_EVT_MODEM_IMS, (uint32_t)msg.type, NULL);
}

/* Executed in cp_rx task context: non-blocking downlink AMR-WB frame sink. */
static void prvVoiceDlCb(const mdm_voice_hdr_t *hdr, const void *payload, void *user)
{
    (void)payload;
    (void)user;
    if (hdr == NULL) {
        return;
    }
    taskENTER_CRITICAL();
    s_st.voice_dl_cnt++;
    s_st.codec = hdr->codec;
    taskEXIT_CRITICAL();
}

/* Executed in cell_at task context when link_id == 1 URC lines arrive. */
static void prvAtUrcCb(int line_id, const char *line, void *arg)
{
    (void)line_id;
    (void)arg;
    if (line == NULL || line[0] == '\0') {
        return;
    }
    s_st.at_urc_cnt++;
    io_printf("[tphone_mdm] AT URC: %s\r\n", line);
    (void)tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

static int prvSendImsMsg(uint16_t type, uint16_t status, uint32_t call_id,
                         uint32_t arg_u32, const char *text)
{
    bw_ims_ipc_msg_t msg;
    int rc;

    if (bw_mdm_chan_is_ready() == 0) {
        return -1;
    }

    memset(&msg, 0, sizeof(msg));
    msg.magic   = BW_IMS_IPC_MAGIC;
    msg.type    = type;
    msg.status  = status;
    msg.call_id = call_id;
    msg.arg_u32 = arg_u32;
    if (text != NULL) {
        snprintf(msg.text, sizeof(msg.text), "%s", text);
    }

    rc = bw_mdm_chan_send_ch(MDM_CHAN_ID_IMS, &msg, sizeof(msg), MDM_CHAN_FLAG_NORMAL);
    if (rc != MODEM_CTL_CHAN_OK) {
        return -1;
    }
    s_st.ims_tx_cnt++;
    return 0;
}

static void prvQueryStartupAt(void)
{
    static const char *const k_cmds[] = {
        "AT+CPIN?",
        "AT+COPS?",
        "AT+CSQ",
        "AT+CIREG?",
        "AT+CCLK?"
    };
    char rx[192];

    for (size_t i = 0u; i < sizeof(k_cmds) / sizeof(k_cmds[0]); i++) {
        memset(rx, 0, sizeof(rx));
        if (u560_at_broker_send_wait(0, k_cmds[i], 1000u, 80u, rx, sizeof(rx)) == U560_AT_BROKER_SUCCESS) {
            prvParseAtResponses(k_cmds[i], rx);
        } else if (i == 0u) {
            break;
        }
    }

    io_printf("[tphone_mdm] AT sync: sim=%u csq=%u(%u bars) ims=%u rat=%u rtc=%04u-%02u-%02u %02u:%02u:%02u\r\n",
              (unsigned)s_st.sim_ready, (unsigned)s_st.csq, (unsigned)s_st.signal_bars,
              (unsigned)s_st.ims_reg, (unsigned)s_st.rat_act,
              (unsigned)s_st.rtc_year, (unsigned)s_st.rtc_mon, (unsigned)s_st.rtc_day,
              (unsigned)s_st.rtc_hour, (unsigned)s_st.rtc_min, (unsigned)s_st.rtc_sec);
    (void)tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
}

static void prvMdmTask(void *arg)
{
    uint8_t dummy_amr[33];
    uint8_t queried_chan = 0u;
    uint32_t ul_tick = 0u;

    (void)arg;
    /* NOTE: Intentionally omit vPortTaskUsesFPU() to maintain zero FPU/NEON usage. */
    memset(dummy_amr, 0x5Au, sizeof(dummy_amr));

    for (uint32_t i = 0u; i < 40u; i++) {
        if (bw_mdm_chan_is_ready() != 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(50u));
    }

    s_st.mdm_chan_ready = (uint8_t)bw_mdm_chan_is_ready();
    s_st.voice_ready    = (uint8_t)bw_mdm_voice_is_ready();
    if (s_st.mdm_chan_ready != 0u) {
        queried_chan = 1u;
        (void)prvSendImsMsg(BW_IMS_MSG_REG_QUERY, 0u, 0u, 0u, "");
    }
    io_printf("[tphone_mdm] mdm_chan ready=%u voice_ready=%u\r\n",
              (unsigned)s_st.mdm_chan_ready, (unsigned)s_st.voice_ready);

    prvQueryStartupAt();

    for (;;) {
        bw_sms_tx_req_t sms_req;

        if (xQueueReceive(s_sms_tx_q, &sms_req, pdMS_TO_TICKS(20u)) == pdTRUE) {
            char pdu_ctrlz[524];
            char rx[128];
            u560_at_broker_result_t rc;

            snprintf(pdu_ctrlz, sizeof(pdu_ctrlz), "%s\x1a", sms_req.pdu_hex);
            memset(rx, 0, sizeof(rx));
            rc = u560_at_broker_cmgs(0, sms_req.tpdu_len, pdu_ctrlz, 4000u, rx, sizeof(rx));
            if (rc == U560_AT_BROKER_SUCCESS) {
                s_st.sms_at_ok_cnt++;
                io_printf("[tphone_mdm] AT+CMGS OK (%s)\r\n", rx);
                (void)tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
            } else {
                io_printf("[tphone_mdm] AT+CMGS failed rc=%d\r\n", (int)rc);
            }
        }

        if (queried_chan == 0u && bw_mdm_chan_is_ready() != 0) {
            queried_chan = 1u;
            s_st.mdm_chan_ready = 1u;
            s_st.voice_ready    = (uint8_t)bw_mdm_voice_is_ready();
            (void)prvSendImsMsg(BW_IMS_MSG_REG_QUERY, 0u, 0u, 0u, "");
            (void)tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
        } else {
            s_st.mdm_chan_ready = (uint8_t)bw_mdm_chan_is_ready();
            s_st.voice_ready    = (uint8_t)bw_mdm_voice_is_ready();
        }

        if (s_st.voice_active != 0u && bw_mdm_voice_is_ready() != 0) {
            mdm_voice_hdr_t hdr;
            memset(&hdr, 0, sizeof(hdr));
            s_voice_seq++;
            hdr.timestamp   = (uint32_t)s_voice_seq * 320u;
            hdr.seq         = s_voice_seq;
            hdr.codec       = MDM_VOICE_CODEC_AMR_WB;
            hdr.frame_type  = 8u;
            hdr.payload_len = (uint16_t)sizeof(dummy_amr);
            hdr.flags       = (s_voice_seq == 1u) ? MDM_VOICE_FLAG_MARKER : 0u;
            hdr.call_id     = s_active_call_id ? s_active_call_id : 1u;
            if (bw_mdm_voice_send_ul(&hdr, dummy_amr) == MODEM_CTL_CHAN_OK) {
                s_st.voice_ul_cnt++;
                ul_tick++;
                if ((ul_tick % 10u) == 1u) {
                    (void)tphone_eventbus_post(TPHONE_EVT_SYS_CHANGED, 0u, NULL);
                }
            }
        } else {
            ul_tick = 0u;
        }
    }
}

void bw_modem_if_init(void)
{
    if (s_inited != 0u) {
        return;
    }
    s_inited = 1u;

    memset(&s_st, 0, sizeof(s_st));
    s_st.csq         = 25u;
    s_st.signal_bars = 4u;
    s_st.rat_act     = 12u;
    s_st.codec       = MDM_VOICE_CODEC_AMR_WB;
    s_st.rtc_year    = 2026u;
    s_st.rtc_mon     = 12u;
    s_st.rtc_day     = 17u;
    s_st.rtc_hour    = 19u;
    s_st.rtc_min     = 30u;
    snprintf(s_st.operator_name, sizeof(s_st.operator_name),
             "\xe4\xb8\xad\xe5\x9b\xbd\xe7\xa7\xbb\xe5\x8a\xa8"); /* 中国移动 */

    s_ims_rx_q = xQueueCreate(BW_MODEM_IMS_QUEUE_LEN, sizeof(bw_ims_ipc_msg_t));
    s_sms_tx_q = xQueueCreate(BW_MODEM_SMS_QUEUE_LEN, sizeof(bw_sms_tx_req_t));

    (void)bw_mdm_chan_register_ch(MDM_CHAN_ID_IMS, prvImsRxCb, NULL);
    (void)bw_mdm_voice_register_dl(prvVoiceDlCb, NULL);
    u560_at_broker_set_urc_handler(prvAtUrcCb, NULL);

    (void)xTaskCreate(prvMdmTask, "tphone_mdm",
                      BW_MODEM_TASK_STACK_BYTES / sizeof(StackType_t),
                      NULL, BW_MODEM_TASK_PRIO, NULL);
}

void bw_modem_process_pending_ims(void)
{
    bw_ims_ipc_msg_t msg;

    if (s_ims_rx_q == NULL) {
        return;
    }

    while (xQueueReceive(s_ims_rx_q, &msg, 0u) == pdTRUE) {
        switch (msg.type) {
        case BW_IMS_IND_REG:
            s_st.ims_reg = (msg.arg_u32 != 0u) ? 1u : 0u;
            s_st.rat_act = (msg.status == 1u) ? 12u : 7u;
            s_st.mdm_chan_ready = (uint8_t)bw_mdm_chan_is_ready();
            s_st.voice_ready    = (uint8_t)bw_mdm_voice_is_ready();
            io_printf("[tphone_mdm] IMS REG_IND reg=%u (%s)\r\n",
                      (unsigned)s_st.ims_reg, msg.text);
            break;

        case BW_IMS_IND_CALL_STATE:
            s_active_call_id = msg.call_id;
            if (msg.arg_u32 == BW_IMS_CALL_ACTIVE) {
                s_st.codec        = (uint8_t)msg.status;
                s_st.voice_active = 1u;
                bw_call_on_ims_connected();
            } else if (msg.arg_u32 == BW_IMS_CALL_INCOMING) {
                s_st.voice_active = 0u;
                bw_call_on_ims_incoming(msg.text);
            } else if (msg.arg_u32 == BW_IMS_CALL_IDLE) {
                s_st.voice_active = 0u;
                s_st.last_dtmf[0] = '\0';
                bw_call_on_ims_ended();
            }
            break;

        case BW_IMS_IND_DTMF_ACK: {
            size_t cur = strlen(s_st.last_dtmf);
            char d = (char)(msg.arg_u32 & 0xFFu);
            if (cur + 1u < sizeof(s_st.last_dtmf) && d != '\0') {
                s_st.last_dtmf[cur]     = d;
                s_st.last_dtmf[cur + 1u] = '\0';
            }
            io_printf("[tphone_mdm] DTMF_ACK '%c'\r\n", d ? d : '?');
            break;
        }

        case BW_IMS_IND_SMS_MT:
            if (msg.text[0] != '\0') {
                (void)bw_sms_inject_rx("10086", msg.text);
            }
            break;

        default:
            break;
        }
    }
}

void bw_modem_get_status(bw_modem_status_t *out)
{
    if (out == NULL) {
        return;
    }
    taskENTER_CRITICAL();
    *out = s_st;
    taskEXIT_CRITICAL();
}

void bw_modem_tick_1s(void)
{
    taskENTER_CRITICAL();
    s_st.rtc_sec++;
    if (s_st.rtc_sec >= 60u) {
        s_st.rtc_sec = 0u;
        s_st.rtc_min++;
        if (s_st.rtc_min >= 60u) {
            s_st.rtc_min = 0u;
            s_st.rtc_hour = (uint8_t)((s_st.rtc_hour + 1u) % 24u);
        }
    }
    taskEXIT_CRITICAL();
}

int bw_modem_ims_dial(const char *number, uint8_t is_sos)
{
    s_st.last_dtmf[0] = '\0';
    s_voice_seq       = 0u;
    return prvSendImsMsg(BW_IMS_MSG_CALL_DIAL, is_sos, 0u, (uint32_t)is_sos, number);
}

int bw_modem_ims_answer(void)
{
    s_voice_seq = 0u;
    return prvSendImsMsg(BW_IMS_MSG_CALL_ANSWER, 0u, s_active_call_id, 0u, "");
}

int bw_modem_ims_hangup(void)
{
    s_st.voice_active = 0u;
    s_st.last_dtmf[0] = '\0';
    return prvSendImsMsg(BW_IMS_MSG_CALL_HANGUP, 0u, s_active_call_id, 0u, "");
}

int bw_modem_ims_dtmf(char digit)
{
    char buf[2] = {digit, '\0'};
    return prvSendImsMsg(BW_IMS_MSG_CALL_DTMF, 0u, s_active_call_id, (uint32_t)(uint8_t)digit, buf);
}

int bw_modem_ims_trigger_sim_mt(const char *number)
{
    return prvSendImsMsg(BW_IMS_MSG_CALL_SIM_MT, 0u, 0u, 0u, number);
}

int bw_modem_sms_submit_pdu(int tpdu_len, const char *pdu_hex)
{
    bw_sms_tx_req_t req;

    if (s_sms_tx_q == NULL || pdu_hex == NULL || tpdu_len <= 0) {
        return -1;
    }
    req.tpdu_len = tpdu_len;
    snprintf(req.pdu_hex, sizeof(req.pdu_hex), "%s", pdu_hex);
    return (xQueueSend(s_sms_tx_q, &req, 0u) == pdTRUE) ? 0 : -1;
}
