/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_sms_service.c
Description : Pure-C SMS PDU codec (GSM-7/UCS-2) & LittleFS store for T-Phone.
***************************************************************************/

#include "bw_sms_service.h"
#include "bw_tphone_store.h"
#include "bw_modem_if.h"
#include "tphone_eventbus.h"
#include "basic_io.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define BW_SMS_MAGIC        0x4257534Du /* "BWSM" */
#define BW_SMS_VERSION      1u
#define BW_SMS_IN_PATH      "/tphone/sms_in.dat"
#define BW_SMS_IN_TMP_PATH  "/tphone/sms_in.tmp"
#define BW_SMS_OUT_PATH     "/tphone/sms_out.dat"
#define BW_SMS_OUT_TMP_PATH "/tphone/sms_out.tmp"

static bw_sms_record_t s_inbox[BW_SMS_MAX_BOX_ENTRIES];
static bw_sms_record_t s_outbox[BW_SMS_MAX_BOX_ENTRIES];
static uint32_t        s_in_cnt   = 0u;
static uint32_t        s_out_cnt  = 0u;
static uint32_t        s_next_id  = 1u;
static uint8_t         s_inited   = 0u;

/* GSM-7 basic table (position -> Unicode codepoint), extracted from mifi_cgi_sms.c */
static const uint16_t s_gsm7_table[128] = {
    '@',    0x00A3, '$',    0x00A5, 0x00E8, 0x00E9, 0x00F9, 0x00EC,
    0x00F2, 0x00C7, '\n',  0x00D8, 0x00F8, '\r',   0x00C5, 0x00E5,
    0x0394, '_',   0x03A6, 0x0393, 0x039B, 0x03A9, 0x03A0, 0x03A8,
    0x03A3, 0x0398, 0x039E, 0x001B, 0x00C6, 0x00E6, 0x00DF, 0x00C9,
    ' ',  '!',  '"',  '#', 0x00A4, '%',  '&',  '\'',
    '(',  ')',  '*',  '+',  ',',  '-',  '.',  '/',
    '0',  '1',  '2',  '3',  '4',  '5',  '6',  '7',
    '8',  '9',  ':',  ';',  '<',  '=',  '>',  '?',
    0x00A1, 'A', 'B', 'C', 'D', 'E', 'F', 'G',
    'H',  'I',  'J',  'K',  'L',  'M',  'N',  'O',
    'P',  'Q',  'R',  'S',  'T',  'U',  'V',  'W',
    'X',  'Y',  'Z', 0x00C4, 0x00D6, 0x00D1, 0x00DC, 0x00A7,
    0x00BF, 'a', 'b', 'c', 'd', 'e', 'f', 'g',
    'h',  'i',  'j',  'k',  'l',  'm',  'n',  'o',
    'p',  'q',  'r',  's',  't',  'u',  'v',  'w',
    'x',  'y',  'z', 0x00E4, 0x00F6, 0x00F1, 0x00FC, 0x00E0
};

static int prvGsm7Pos(uint32_t cp)
{
    for (int i = 0; i < 128; i++) {
        if ((uint32_t)s_gsm7_table[i] == cp) {
            return i;
        }
    }
    return -1;
}

static uint32_t prvUtf8Next(const char **p)
{
    const uint8_t *s = (const uint8_t *)*p;
    uint32_t cp;
    if (*s == 0u) return 0u;
    if (s[0] < 0x80u) { cp = s[0]; *p += 1; return cp; }
    if (s[0] < 0xE0u && s[1] != 0u) {
        cp = (uint32_t)((s[0] & 0x1Fu) << 6) | (s[1] & 0x3Fu);
        *p += 2;
        return cp;
    }
    if (s[0] < 0xF0u && s[1] != 0u && s[2] != 0u) {
        cp = (uint32_t)((s[0] & 0x0Fu) << 12) |
             (uint32_t)((s[1] & 0x3Fu) << 6)  |
             (uint32_t)(s[2] & 0x3Fu);
        *p += 3;
        return cp;
    }
    *p += 1;
    return 0xFFFDu;
}

static int prvCpToUtf8(uint32_t cp, char *out)
{
    if (cp < 0x80u)    { out[0] = (char)cp; return 1; }
    if (cp < 0x800u)   { out[0] = (char)(0xC0u | (cp >> 6)); out[1] = (char)(0x80u | (cp & 0x3Fu)); return 2; }
    if (cp < 0x10000u) { out[0] = (char)(0xE0u | (cp >> 12)); out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu)); out[2] = (char)(0x80u | (cp & 0x3Fu)); return 3; }
    out[0] = (char)(0xF0u | (cp >> 18)); out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu)); out[3] = (char)(0x80u | (cp & 0x3Fu));
    return 4;
}

static uint8_t prvHexNibble(char c)
{
    if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (uint8_t)(c - 'a' + 10u);
    if (c >= 'A' && c <= 'F') return (uint8_t)(c - 'A' + 10u);
    return 0u;
}

static int prvHexToBytes(const char *hex, uint8_t *out, int out_max)
{
    int n = 0;
    while (hex[0] != '\0' && hex[1] != '\0' && n < out_max) {
        out[n++] = (uint8_t)((prvHexNibble(hex[0]) << 4) | prvHexNibble(hex[1]));
        hex += 2;
    }
    return n;
}

static void prvBytesToHex(const uint8_t *in, size_t n, char *out)
{
    static const char hx[] = "0123456789ABCDEF";
    for (size_t i = 0u; i < n; i++) {
        out[i * 2u]      = hx[(in[i] >> 4) & 0x0Fu];
        out[i * 2u + 1u] = hx[in[i] & 0x0Fu];
    }
    out[n * 2u] = '\0';
}

static int prvBcdByte(uint8_t b)
{
    return (int)(b & 0x0Fu) * 10 + (int)((b >> 4) & 0x0Fu);
}

static uint32_t prvSctsToUtc(const uint8_t *scts)
{
    static const uint16_t days_mo[12] = {0,31,59,90,120,151,181,212,243,273,304,334};
    int yy = prvBcdByte(scts[0]);
    int mo = prvBcdByte(scts[1]);
    int dd = prvBcdByte(scts[2]);
    int hh = prvBcdByte(scts[3]);
    int mi = prvBcdByte(scts[4]);
    int ss = prvBcdByte(scts[5]);
    int tz_raw = (int)scts[6];
    int tz_sign = (tz_raw & 0x08) ? -1 : 1;
    int tz_q    = prvBcdByte((uint8_t)(tz_raw & 0xF7u));
    int year = 2000 + yy;
    uint32_t days = 0u;
    int is_leap;

    if (mo < 1 || mo > 12) mo = 1;
    if (dd < 1 || dd > 31) dd = 1;
    for (int y = 1970; y < year; y++) {
        days += (uint32_t)(((y % 4 == 0) && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365);
    }
    is_leap = ((year % 4 == 0) && (year % 100 != 0 || year % 400 == 0));
    days += (uint32_t)days_mo[mo - 1];
    if (mo > 2 && is_leap) days++;
    days += (uint32_t)(dd - 1);
    uint32_t utc = days * 86400u + (uint32_t)(hh * 3600 + mi * 60 + ss);
    int32_t tz_s = tz_sign * tz_q * 15 * 60;
    return (uint32_t)((int32_t)utc - tz_s);
}

static int prvGsm7Unpack(const uint8_t *packed, int packed_bytes, int bit_offset,
                         int num_chars, uint8_t *out)
{
    int i;
    for (i = 0; i < num_chars; i++) {
        int bit_start = bit_offset + i * 7;
        int byte_idx  = bit_start / 8;
        int bit_off   = bit_start % 8;
        uint16_t word;
        if (byte_idx >= packed_bytes) break;
        word = (uint16_t)packed[byte_idx];
        if (bit_off > 1 && byte_idx + 1 < packed_bytes) {
            word |= ((uint16_t)packed[byte_idx + 1]) << 8;
        }
        out[i] = (uint8_t)((word >> bit_off) & 0x7Fu);
    }
    return i;
}

int bw_sms_needs_ucs2(const char *utf8)
{
    const char *p = utf8;
    if (p == NULL) return 0;
    while (*p != '\0') {
        uint32_t cp = prvUtf8Next(&p);
        if (cp == 0u) break;
        if (prvGsm7Pos(cp) < 0) return 1;
    }
    return 0;
}

int bw_sms_encode_submit_pdu(const char *to, const char *utf8_text,
                             char *pdu_hex_out, size_t pdu_hex_cap, int *tpdu_len_out)
{
    uint8_t pdu[256];
    int pos = 0;
    int use_ucs2;
    const char *num;
    int ndigits;

    if (to == NULL || utf8_text == NULL || pdu_hex_out == NULL) {
        return 0;
    }

    use_ucs2 = bw_sms_needs_ucs2(utf8_text);
    pdu[pos++] = 0x00u; /* SMSC default */
    pdu[pos++] = 0x11u; /* MTI=SUBMIT, VPF=relative */
    pdu[pos++] = 0x00u; /* MR */

    num = (*to == '+') ? (to + 1) : to;
    ndigits = (int)strlen(num);
    if (ndigits > 20) ndigits = 20;
    pdu[pos++] = (uint8_t)ndigits;
    pdu[pos++] = (*to == '+') ? 0x91u : 0x81u;
    for (int i = 0; i < ndigits; i += 2) {
        uint8_t lo = (uint8_t)(num[i] - '0');
        uint8_t hi = (i + 1 < ndigits) ? (uint8_t)(num[i + 1] - '0') : 0x0Fu;
        pdu[pos++] = (uint8_t)((hi << 4) | lo);
    }

    pdu[pos++] = 0x00u; /* PID */
    pdu[pos++] = use_ucs2 ? 0x08u : 0x00u; /* DCS */
    pdu[pos++] = 167u;  /* VP: 24h */

    if (use_ucs2) {
        const char *p = utf8_text;
        uint8_t ud[140];
        int ud_bytes = 0;
        while (*p != '\0' && ud_bytes + 1 < 140) {
            uint32_t cp = prvUtf8Next(&p);
            if (cp == 0u) break;
            if (cp > 0xFFFFu) cp = 0xFFFDu;
            ud[ud_bytes++] = (uint8_t)(cp >> 8);
            ud[ud_bytes++] = (uint8_t)(cp & 0xFFu);
        }
        pdu[pos++] = (uint8_t)ud_bytes;
        memcpy(&pdu[pos], ud, (size_t)ud_bytes);
        pos += ud_bytes;
    } else {
        const char *p = utf8_text;
        uint8_t gsm[160];
        int n_gsm = 0;
        uint16_t accum = 0u;
        int nbits = 0;
        while (*p != '\0' && n_gsm < 160) {
            uint32_t cp = prvUtf8Next(&p);
            if (cp == 0u) break;
            int gp = prvGsm7Pos(cp);
            gsm[n_gsm++] = (uint8_t)(gp < 0 ? '?' : gp);
        }
        pdu[pos++] = (uint8_t)n_gsm;
        for (int i = 0; i < n_gsm; i++) {
            accum |= (uint16_t)((gsm[i] & 0x7Fu) << nbits);
            nbits += 7;
            if (nbits >= 8) {
                pdu[pos++] = (uint8_t)(accum & 0xFFu);
                accum >>= 8;
                nbits -= 8;
            }
        }
        if (nbits > 0) pdu[pos++] = (uint8_t)(accum & 0xFFu);
    }

    if (tpdu_len_out != NULL) *tpdu_len_out = pos - 1;
    if ((size_t)(pos * 2 + 1) > pdu_hex_cap) return 0;
    prvBytesToHex(pdu, (size_t)pos, pdu_hex_out);
    return 1;
}

int bw_sms_decode_deliver_pdu(const char *pdu_hex, char *from_out, size_t from_cap,
                              char *utf8_out, size_t utf8_cap, uint32_t *utc_out)
{
    uint8_t pdu[300];
    int pdu_bytes;
    int pos = 0;
    int smsc_len, oa_len_digits, oa_bytes, ton, dcs, udl, udhi;
    uint8_t oa_type;
    const uint8_t *oa_data;
    const uint8_t *scts;
    const uint8_t *ud;

    if (pdu_hex == NULL) return 0;
    pdu_bytes = prvHexToBytes(pdu_hex, pdu, (int)sizeof(pdu));
    if (pdu_bytes < 12) return 0;

    smsc_len = (int)pdu[pos];
    pos += 1 + smsc_len;
    if (pos + 7 > pdu_bytes) return 0;

    if ((pdu[pos] & 0x03u) != 0x00u) return 0; /* must be SMS-DELIVER */
    udhi = ((pdu[pos] & 0x40u) != 0u) ? 1 : 0;
    pos++;

    oa_len_digits = (int)pdu[pos++];
    oa_type       = pdu[pos++];
    oa_bytes      = (oa_len_digits + 1) / 2;
    if (pos + oa_bytes + 3 > pdu_bytes) return 0;
    oa_data = &pdu[pos];
    pos += oa_bytes;

    ton = (int)((oa_type >> 4) & 0x07u);
    if (from_out != NULL && from_cap > 0u) {
        size_t fi = 0u;
        if (ton == 5) {
            int num_chars = oa_len_digits * 4 / 7;
            uint8_t gsm_buf[32];
            if (num_chars > (int)sizeof(gsm_buf)) num_chars = (int)sizeof(gsm_buf);
            num_chars = prvGsm7Unpack(oa_data, oa_bytes, 0, num_chars, gsm_buf);
            for (int k = 0; k < num_chars && fi + 4u < from_cap; k++) {
                uint32_t cp = (gsm_buf[k] < 128u) ? (uint32_t)s_gsm7_table[gsm_buf[k]] : '?';
                fi += (size_t)prvCpToUtf8(cp, from_out + fi);
            }
        } else {
            if (oa_type == 0x91u && fi < from_cap - 1u) from_out[fi++] = '+';
            for (int k = 0; k < oa_len_digits && fi < from_cap - 1u; k++) {
                uint8_t nib = (k % 2 == 0) ? (oa_data[k / 2] & 0x0Fu) : ((oa_data[k / 2] >> 4) & 0x0Fu);
                if (nib == 0x0Fu) break;
                from_out[fi++] = (char)('0' + nib);
            }
        }
        from_out[fi] = '\0';
    }

    pos++; /* PID */
    if (pos >= pdu_bytes) return 0;
    dcs = (int)pdu[pos++];
    if (pos + 7 > pdu_bytes) return 0;
    scts = &pdu[pos];
    pos += 7;
    if (utc_out != NULL) *utc_out = prvSctsToUtc(scts);

    if (pos >= pdu_bytes) return 0;
    udl = (int)pdu[pos++];
    ud  = &pdu[pos];

    if (utf8_out != NULL && utf8_cap > 0u) {
        size_t ti = 0u;
        int use_ucs2 = ((dcs & 0x0Cu) == 0x08u);
        utf8_out[0] = '\0';
        if (use_ucs2) {
            int hdr = (udhi && udl > 0) ? ((int)ud[0] + 1) : 0;
            if (udl > pdu_bytes - pos || hdr > udl) return 0;
            for (int k = hdr; k + 1 < udl && pos + k + 1 < pdu_bytes && ti + 4u < utf8_cap; k += 2) {
                uint32_t cp = ((uint32_t)ud[k] << 8) | (uint32_t)ud[k + 1];
                ti += (size_t)prvCpToUtf8(cp, utf8_out + ti);
            }
        } else {
            uint8_t gsm_buf[165];
            int avail = pdu_bytes - pos;
            int hdr_bytes = (udhi && avail > 0) ? ((int)ud[0] + 1) : 0;
            int hdr_septets = (hdr_bytes * 8 + 6) / 7;
            int bit_off = hdr_septets * 7;
            int nchars = udl - hdr_septets;
            if (nchars < 0) return 0;
            if (nchars > 160) nchars = 160;
            nchars = prvGsm7Unpack(ud, avail, bit_off, nchars, gsm_buf);
            for (int k = 0; k < nchars && ti + 4u < utf8_cap; k++) {
                if (gsm_buf[k] == 0x1Bu) {
                    k++;
                    if (k < nchars && ti < utf8_cap - 1u) utf8_out[ti++] = '?';
                } else if (gsm_buf[k] < 128u) {
                    ti += (size_t)prvCpToUtf8((uint32_t)s_gsm7_table[gsm_buf[k]], utf8_out + ti);
                }
            }
        }
        utf8_out[ti] = '\0';
    }
    return 1;
}

static void prvSaveBox(bw_sms_box_t box)
{
    bw_store_hdr_t hdr;
    hdr.magic   = BW_SMS_MAGIC;
    hdr.version = BW_SMS_VERSION;
    hdr.next_id = s_next_id;
    if (box == BW_SMS_BOX_INBOX) {
        hdr.count = (uint16_t)s_in_cnt;
        (void)bw_tphone_store_save(BW_SMS_IN_PATH, BW_SMS_IN_TMP_PATH, &hdr,
                                   s_inbox, (size_t)s_in_cnt * sizeof(bw_sms_record_t));
    } else {
        hdr.count = (uint16_t)s_out_cnt;
        (void)bw_tphone_store_save(BW_SMS_OUT_PATH, BW_SMS_OUT_TMP_PATH, &hdr,
                                   s_outbox, (size_t)s_out_cnt * sizeof(bw_sms_record_t));
    }
}

static uint32_t prvInsertFront(bw_sms_box_t box, const char *peer, const char *text,
                               uint8_t read_flag, uint32_t ts_s)
{
    bw_sms_record_t rec;
    bw_sms_record_t *arr = (box == BW_SMS_BOX_INBOX) ? s_inbox : s_outbox;
    uint32_t *cnt_p      = (box == BW_SMS_BOX_INBOX) ? &s_in_cnt : &s_out_cnt;
    uint32_t move_cnt;

    if (peer == NULL || text == NULL) return 0u;
    memset(&rec, 0, sizeof(rec));
    rec.id          = s_next_id++;
    rec.box         = (uint8_t)box;
    rec.read_flag   = read_flag;
    rec.encoding    = (uint8_t)(bw_sms_needs_ucs2(text) ? 1u : 0u);
    rec.timestamp_s = (ts_s != 0u) ? ts_s : (uint32_t)(xTaskGetTickCount() / configTICK_RATE_HZ);
    strncpy(rec.peer, peer, sizeof(rec.peer) - 1u);
    strncpy(rec.text, text, sizeof(rec.text) - 1u);

    move_cnt = (*cnt_p >= BW_SMS_MAX_BOX_ENTRIES) ? (BW_SMS_MAX_BOX_ENTRIES - 1u) : *cnt_p;
    if (move_cnt > 0u) {
        memmove(&arr[1], &arr[0], (size_t)move_cnt * sizeof(bw_sms_record_t));
    }
    arr[0] = rec;
    if (*cnt_p < BW_SMS_MAX_BOX_ENTRIES) {
        (*cnt_p)++;
    }
    return rec.id;
}

void bw_sms_init(void)
{
    bw_store_hdr_t hdr;
    uint8_t loaded_in = 0u;

    if (s_inited != 0u) return;
    s_inited = 1u;
    memset(s_inbox, 0, sizeof(s_inbox));
    memset(s_outbox, 0, sizeof(s_outbox));

    if (bw_tphone_store_load(BW_SMS_IN_PATH, BW_SMS_MAGIC, BW_SMS_VERSION,
                             s_inbox, sizeof(s_inbox), &hdr) == 0 &&
        hdr.count <= BW_SMS_MAX_BOX_ENTRIES) {
        s_in_cnt = hdr.count;
        if (hdr.next_id > s_next_id) s_next_id = hdr.next_id;
        loaded_in = 1u;
    }
    if (bw_tphone_store_load(BW_SMS_OUT_PATH, BW_SMS_MAGIC, BW_SMS_VERSION,
                             s_outbox, sizeof(s_outbox), &hdr) == 0 &&
        hdr.count <= BW_SMS_MAX_BOX_ENTRIES) {
        s_out_cnt = hdr.count;
        if (hdr.next_id > s_next_id) s_next_id = hdr.next_id;
    }

    if (loaded_in == 0u) {
        /* Seed initial Inbox messages (CJK chars verified in simsun_16_cjk) */
        (void)prvInsertFront(BW_SMS_BOX_INBOX, "10086",
                             "5G VoLTE Ready. Welcome to U560 T-Phone!", 1u, 1u);
        (void)prvInsertFront(BW_SMS_BOX_INBOX, "13800138000",
                             "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xb8\x96\xe7\x95\x8c\xef\xbc\x8c\xe7\xb3\xbb\xe7\xbb\x9f\xe9\x80\x9a\xe7\x9f\xa5\xe4\xbf\xa1\xe6\x81\xaf", /* 你好世界，系统通知信息 */
                             0u, 2u);
        prvSaveBox(BW_SMS_BOX_INBOX);
        io_printf("[tphone_sms] seeded %lu inbox messages\r\n", (unsigned long)s_in_cnt);
    } else {
        io_printf("[tphone_sms] loaded in=%lu out=%lu\r\n",
                  (unsigned long)s_in_cnt, (unsigned long)s_out_cnt);
    }
}

uint32_t bw_sms_count(bw_sms_box_t box)
{
    return (box == BW_SMS_BOX_INBOX) ? s_in_cnt : s_out_cnt;
}

uint32_t bw_sms_unread_count(void)
{
    uint32_t c = 0u;
    for (uint32_t i = 0u; i < s_in_cnt; i++) {
        if (s_inbox[i].read_flag == 0u) c++;
    }
    return c;
}

int bw_sms_get(bw_sms_box_t box, uint32_t idx, bw_sms_record_t *out)
{
    uint32_t cnt = (box == BW_SMS_BOX_INBOX) ? s_in_cnt : s_out_cnt;
    const bw_sms_record_t *arr = (box == BW_SMS_BOX_INBOX) ? s_inbox : s_outbox;
    if (out == NULL || idx >= cnt) return -1;
    *out = arr[idx];
    return 0;
}

int bw_sms_get_by_id(bw_sms_box_t box, uint32_t id, bw_sms_record_t *out)
{
    uint32_t cnt = (box == BW_SMS_BOX_INBOX) ? s_in_cnt : s_out_cnt;
    const bw_sms_record_t *arr = (box == BW_SMS_BOX_INBOX) ? s_inbox : s_outbox;
    for (uint32_t i = 0u; i < cnt; i++) {
        if (arr[i].id == id) {
            if (out != NULL) *out = arr[i];
            return 0;
        }
    }
    return -1;
}

void bw_sms_mark_read(uint32_t id)
{
    for (uint32_t i = 0u; i < s_in_cnt; i++) {
        if (s_inbox[i].id == id && s_inbox[i].read_flag == 0u) {
            s_inbox[i].read_flag = 1u;
            prvSaveBox(BW_SMS_BOX_INBOX);
            tphone_eventbus_post(TPHONE_EVT_SMS_CHANGED, id, NULL);
            break;
        }
    }
}

int bw_sms_delete(bw_sms_box_t box, uint32_t id)
{
    bw_sms_record_t *arr = (box == BW_SMS_BOX_INBOX) ? s_inbox : s_outbox;
    uint32_t *cnt_p      = (box == BW_SMS_BOX_INBOX) ? &s_in_cnt : &s_out_cnt;
    for (uint32_t i = 0u; i < *cnt_p; i++) {
        if (arr[i].id == id) {
            for (uint32_t j = i; j + 1u < *cnt_p; j++) {
                arr[j] = arr[j + 1u];
            }
            (*cnt_p)--;
            prvSaveBox(box);
            tphone_eventbus_post(TPHONE_EVT_SMS_CHANGED, id, NULL);
            return 0;
        }
    }
    return -1;
}

uint32_t bw_sms_send(const char *to, const char *utf8_text)
{
    char pdu_hex[520];
    int tpdu_len = 0;
    uint32_t id;

    if (to == NULL || to[0] == '\0' || utf8_text == NULL || utf8_text[0] == '\0') {
        return 0u;
    }

    if (bw_sms_encode_submit_pdu(to, utf8_text, pdu_hex, sizeof(pdu_hex), &tpdu_len) != 0) {
        io_printf("[tphone_sms] encoded SUBMIT PDU (%d bytes, %s) -> %s\r\n",
                  tpdu_len, bw_sms_needs_ucs2(utf8_text) ? "UCS2" : "GSM7", to);
        (void)bw_modem_sms_submit_pdu(tpdu_len, pdu_hex);
    }

    id = prvInsertFront(BW_SMS_BOX_OUTBOX, to, utf8_text, 1u, 0u);
    if (id != 0u) {
        prvSaveBox(BW_SMS_BOX_OUTBOX);
        tphone_eventbus_post(TPHONE_EVT_SMS_CHANGED, id, to);
    }
    return id;
}

uint32_t bw_sms_inject_rx(const char *from, const char *utf8_text)
{
    uint32_t id = prvInsertFront(BW_SMS_BOX_INBOX, from, utf8_text, 0u, 0u);
    if (id != 0u) {
        prvSaveBox(BW_SMS_BOX_INBOX);
        tphone_eventbus_post(TPHONE_EVT_SMS_RX, id, from);
        tphone_eventbus_post(TPHONE_EVT_SMS_CHANGED, id, from);
    }
    return id;
}

uint32_t bw_sms_inject_rx_pdu(const char *pdu_hex)
{
    char from[BW_SMS_PEER_MAX];
    char text[BW_SMS_TEXT_MAX];
    uint32_t utc = 0u;
    uint32_t id;

    if (bw_sms_decode_deliver_pdu(pdu_hex, from, sizeof(from), text, sizeof(text), &utc) == 0) {
        return 0u;
    }
    id = prvInsertFront(BW_SMS_BOX_INBOX, from, text, 0u, utc);
    if (id != 0u) {
        prvSaveBox(BW_SMS_BOX_INBOX);
        tphone_eventbus_post(TPHONE_EVT_SMS_RX, id, from);
        tphone_eventbus_post(TPHONE_EVT_SMS_CHANGED, id, from);
    }
    return id;
}
