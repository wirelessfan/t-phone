/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_cli.c
Description : FreeRTOS CLI command for U560 T-Phone status, IME, DB & control.
***************************************************************************/

#include "tphone_app.h"
#include "tphone_keys.h"
#include "fwp_panel_drv.h"
#include "tphone_page_mgr.h"
#include "tphone_ime.h"
#include "bw_pb_service.h"
#include "bw_cl_service.h"
#include "bw_sms_service.h"
#include "bw_call_service.h"
#include "bw_modem_if.h"
#include "cli_app.h"
#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"

#include <stdlib.h>
#include <string.h>

static int prvEquals(const char *p, BaseType_t len, const char *word)
{
    return p != NULL && len >= 0 && (size_t)len == strlen(word) &&
           memcmp(p, word, (size_t)len) == 0;
}

static void prvCopyParam(const char *p, BaseType_t len, char *out, size_t cap)
{
    size_t n;
    if (p == NULL || len <= 0 || out == NULL || cap == 0u) {
        if (out != NULL && cap > 0u) out[0] = '\0';
        return;
    }
    n = ((size_t)len >= cap) ? (cap - 1u) : (size_t)len;
    memcpy(out, p, n);
    out[n] = '\0';
}

static uint16_t prvParseKeyToken(const char *p, BaseType_t len)
{
    char buf[24];
    prvCopyParam(p, len, buf, sizeof(buf));
    if (buf[0] == '\0') return 0u;
    if (len == 1) return (uint16_t)(uint8_t)buf[0];

    if (strcmp(buf, "CALL") == 0) return TPHONE_KEY_CALL;
    if (strcmp(buf, "HANGUP") == 0 || strcmp(buf, "END") == 0) return TPHONE_KEY_HANGUP;
    if (strcmp(buf, "HF") == 0 || strcmp(buf, "HANDSFREE") == 0) return TPHONE_KEY_HANDSFREE;
    if (strcmp(buf, "MUTE") == 0) return TPHONE_KEY_MUTE;
    if (strcmp(buf, "SOS") == 0) return TPHONE_KEY_SOS;
    if (strcmp(buf, "OK") == 0) return TPHONE_KEY_OK;
    if (strcmp(buf, "UP") == 0) return TPHONE_KEY_UP;
    if (strcmp(buf, "DOWN") == 0) return TPHONE_KEY_DOWN;
    if (strcmp(buf, "LEFT") == 0) return TPHONE_KEY_LEFT;
    if (strcmp(buf, "RIGHT") == 0) return TPHONE_KEY_RIGHT;
    if (strcmp(buf, "LSK") == 0 || strcmp(buf, "MENU") == 0) return TPHONE_KEY_LSK;
    if (strcmp(buf, "RSK") == 0 || strcmp(buf, "CLEAR") == 0) return TPHONE_KEY_RSK;
    if (strcmp(buf, "BACK") == 0) return TPHONE_KEY_BACK;
    if (strcmp(buf, "HOOK") == 0) return TPHONE_KEY_HOOK;
    if (strcmp(buf, "M1") == 0) return TPHONE_KEY_M1;
    if (strcmp(buf, "M2") == 0) return TPHONE_KEY_M2;
    if (strcmp(buf, "M3") == 0) return TPHONE_KEY_M3;
    if (strcmp(buf, "SIM_CALL") == 0) return TPHONE_KEY_SIM_INCOMING;
    if (strcmp(buf, "SIM_SMS") == 0) return TPHONE_KEY_SIM_SMS_RX;
    return (uint16_t)strtoul(buf, NULL, 0);
}

static BaseType_t prvTphoneCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                   const char *pcCommandString)
{
    BaseType_t l1 = 0, l2 = 0, l3 = 0, l4 = 0;
    const char *p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &l1);
    const char *p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &l2);
    const char *p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &l3);
    const char *p4 = FreeRTOS_CLIGetParameter(pcCommandString, 4, &l4);

    (void)pcWriteBuffer;
    (void)xWriteBufferLen;

    if (p1 == NULL || prvEquals(p1, l1, "status")) {
        fwp_panel_stats_t ps;
        tphone_ui_status_t ui;
        char stk[96];
        fwp_panel_get_stats(&ps);
        tphone_app_get_status(&ui);
        tphone_pm_dump_stack(stk, sizeof(stk));
        cli_app_printf("tphone panel=%u host=%u offhook=%u flush=%lu irq=%lu rx=%lu drop=%lu\r\n"
                       "tphone state=%u dial=\"%s\" hf=%u mute=%u vol=%u wifi=%u last=0x%04x(%s) stack=[%s]\r\n",
                       (unsigned)ps.present, (unsigned)ps.host_connected, (unsigned)ps.offhook,
                       (unsigned long)ps.flush_cnt, (unsigned long)ps.irq_cnt,
                       (unsigned long)ps.key_rx_cnt, (unsigned long)ps.key_drop_cnt,
                       (unsigned)ui.state, ui.dial_buf,
                       (unsigned)ui.handsfree, (unsigned)ui.mute, (unsigned)ui.vol,
                       (unsigned)ui.wifi_on, (unsigned)ui.last_key,
                       tphone_key_name(ui.last_key), stk);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "page")) {
        char stk[128];
        tphone_pm_dump_stack(stk, sizeof(stk));
        cli_app_printf("tphone stack (depth=%d preempt=%d): [%s]\r\n",
                       tphone_pm_depth(), tphone_pm_is_preempting(), stk);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "key") && p2 != NULL) {
        uint16_t k = prvParseKeyToken(p2, l2);
        if (k == 0u) {
            cli_app_printf("tphone: invalid key token\r\n");
        } else {
            tphone_app_inject_key(k, 1u);
            tphone_app_inject_key(k, 0u);
            cli_app_printf("tphone: injected key 0x%04x (%s)\r\n",
                           (unsigned)k, tphone_key_name(k));
        }
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "dial") && p2 != NULL && l2 > 0 && l2 < 32) {
        char digits[32];
        prvCopyParam(p2, l2, digits, sizeof(digits));
        tphone_app_inject_dial(digits);
        cli_app_printf("tphone: dialed \"%s\"\r\n", digits);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "incoming")) {
        char num[32] = "13800138000";
        if (p2 != NULL) prvCopyParam(p2, l2, num, sizeof(num));
        bw_call_inject_incoming(num);
        cli_app_printf("tphone: simulated incoming call from %s\r\n", num);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "sms_rx") && p2 != NULL && p3 != NULL) {
        char from[24];
        prvCopyParam(p2, l2, from, sizeof(from));
        uint32_t id = bw_sms_inject_rx(from, p3);
        cli_app_printf("tphone: injected rx sms id=%lu from=%s\r\n", (unsigned long)id, from);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "sms_pdu") && p2 != NULL) {
        char hex[384];
        prvCopyParam(p2, l2, hex, sizeof(hex));
        uint32_t id = bw_sms_inject_rx_pdu(hex);
        cli_app_printf("tphone: decoded rx pdu -> id=%lu\r\n", (unsigned long)id);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "pb")) {
        if (p2 == NULL || prvEquals(p2, l2, "list")) {
            uint32_t cnt = bw_pb_count();
            cli_app_printf("pb count=%lu\r\n", (unsigned long)cnt);
            for (uint32_t i = 0u; i < cnt; i++) {
                bw_pb_entry_t e;
                if (bw_pb_get(i, &e) == 0) {
                    cli_app_printf("  #%lu id=%lu name=\"%s\" num=%s spd=M%u\r\n",
                                   (unsigned long)i, (unsigned long)e.id,
                                   e.name, e.number, (unsigned)e.speed_dial);
                }
            }
            return pdFALSE;
        }
        if (prvEquals(p2, l2, "add") && p3 != NULL && p4 != NULL) {
            char nm[40], num[24];
            prvCopyParam(p3, l3, nm, sizeof(nm));
            prvCopyParam(p4, l4, num, sizeof(num));
            uint32_t id = bw_pb_add(nm, num, 0u);
            cli_app_printf("pb added id=%lu (%s / %s)\r\n", (unsigned long)id, nm, num);
            return pdFALSE;
        }
    }

    if (prvEquals(p1, l1, "cl")) {
        uint32_t cnt = bw_cl_count(BW_CL_FILTER_ALL);
        cli_app_printf("cl count=%lu missed_unread=%lu\r\n",
                       (unsigned long)cnt, (unsigned long)bw_cl_unread_missed_count());
        for (uint32_t i = 0u; i < cnt && i < 20u; i++) {
            bw_cl_entry_t e;
            if (bw_cl_get(BW_CL_FILTER_ALL, i, &e) == 0) {
                cli_app_printf("  #%lu type=%u num=%s name=\"%s\" dur=%lus\r\n",
                               (unsigned long)i, (unsigned)e.type, e.number, e.name,
                               (unsigned long)e.duration_s);
            }
        }
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "sms")) {
        uint32_t in_cnt  = bw_sms_count(BW_SMS_BOX_INBOX);
        uint32_t out_cnt = bw_sms_count(BW_SMS_BOX_OUTBOX);
        cli_app_printf("sms inbox=%lu (unread=%lu) outbox=%lu\r\n",
                       (unsigned long)in_cnt, (unsigned long)bw_sms_unread_count(),
                       (unsigned long)out_cnt);
        for (uint32_t i = 0u; i < in_cnt && i < 10u; i++) {
            bw_sms_record_t r;
            if (bw_sms_get(BW_SMS_BOX_INBOX, i, &r) == 0) {
                cli_app_printf("  [IN]  id=%lu rd=%u from=%s text=\"%s\"\r\n",
                               (unsigned long)r.id, (unsigned)r.read_flag, r.peer, r.text);
            }
        }
        for (uint32_t i = 0u; i < out_cnt && i < 10u; i++) {
            bw_sms_record_t r;
            if (bw_sms_get(BW_SMS_BOX_OUTBOX, i, &r) == 0) {
                cli_app_printf("  [OUT] id=%lu to=%s text=\"%s\"\r\n",
                               (unsigned long)r.id, r.peer, r.text);
            }
        }
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "ime") && p2 != NULL && p3 != NULL) {
        char digits[24];
        char res[128];
        int is_en = prvEquals(p2, l2, "en");
        prvCopyParam(p3, l3, digits, sizeof(digits));
        int cnt = tphone_ime_selftest_query(digits, is_en, res, sizeof(res));
        cli_app_printf("spim %s \"%s\" -> cnt=%d [%s]\r\n",
                       is_en ? "EN9K" : "PY9K", digits, cnt, res);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "modem")) {
        bw_modem_status_t st;
        bw_modem_get_status(&st);
        cli_app_printf("tphone modem sim=%u ims=%u rat=%u csq=%u bars=%u op=\"%s\" "
                       "rtc=%04u-%02u-%02u %02u:%02u:%02u (valid=%u)\r\n"
                       "tphone ipc mdm_chan=%u voice_ready=%u voice_act=%u codec=%u "
                       "ims_tx=%lu ims_rx=%lu urc=%lu cmgs_ok=%lu ul=%lu dl=%lu dtmf=\"%s\"\r\n",
                       (unsigned)st.sim_ready, (unsigned)st.ims_reg, (unsigned)st.rat_act,
                       (unsigned)st.csq, (unsigned)st.signal_bars, st.operator_name,
                       (unsigned)st.rtc_year, (unsigned)st.rtc_mon, (unsigned)st.rtc_day,
                       (unsigned)st.rtc_hour, (unsigned)st.rtc_min, (unsigned)st.rtc_sec,
                       (unsigned)st.rtc_valid,
                       (unsigned)st.mdm_chan_ready, (unsigned)st.voice_ready,
                       (unsigned)st.voice_active, (unsigned)st.codec,
                       (unsigned long)st.ims_tx_cnt, (unsigned long)st.ims_rx_cnt,
                       (unsigned long)st.at_urc_cnt, (unsigned long)st.sms_at_ok_cnt,
                       (unsigned long)st.voice_ul_cnt, (unsigned long)st.voice_dl_cnt,
                       st.last_dtmf);
        return pdFALSE;
    }

    if (prvEquals(p1, l1, "dtmf") && p2 != NULL && l2 > 0) {
        bw_call_send_dtmf(p2[0]);
        cli_app_printf("tphone: sent dtmf '%c'\r\n", p2[0]);
        return pdFALSE;
    }

    cli_app_printf("usage: tphone [status|page|modem|dtmf <ch>|key <tok>|dial <num>|incoming [num]|"
                   "sms_rx <from> <txt>|sms_pdu <hex>|pb [list|add <name> <num>]|"
                   "cl|sms|ime <py|en> <digits>]\r\n");
    return pdFALSE;
}

void tphone_cli_register(void)
{
    static const CLI_Command_Definition_t cmd = {
        "tphone",
        "tphone [...]: T-Phone MMI status, PageManager, SPIM IME, PB/CL/SMS CLI\r\n",
        prvTphoneCommand,
        -1
    };
    (void)FreeRTOS_CLIRegisterCommand(&cmd);
}
