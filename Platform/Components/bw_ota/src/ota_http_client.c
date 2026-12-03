/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ota_http_client.c
Description : Firmware update checks and downloads over HTTP.
History:
***************************************************************************/

#include "ota_http_client.h"

#include "ap_version_autogen.h"
#include "basic_io.h"
#include "bw_http_client.h"
#include "FreeRTOS.h"
#include "task.h"

#if defined(U560_MBEDTLS_SHA256_ENABLE) && (U560_MBEDTLS_SHA256_ENABLE == 1)
#include "mbedtls/sha256.h"
#define OTA_HTTP_HAS_SHA256 1
#else
#define OTA_HTTP_HAS_SHA256 0
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OTA_HTTP_TX_BUF_SIZE 1024
#define OTA_HTTP_JSON_BUF_MAX 2048
#define OTA_HTTP_TIMEOUT_MS 10000

#ifndef OTA_HTTP_USE_HTTPS
#define OTA_HTTP_USE_HTTPS 1
#endif

#ifndef OTA_HTTP_CA_MODE
#define OTA_HTTP_CA_MODE BW_HTTP_CA_PRIVATE
#endif

#include "board_config.h"
#include "u560_mod.h"

#define OTA_HTTP_LOGE(...) u560_log_printf(U560_LOG_OTA, U560_LOG_ERROR, __VA_ARGS__)

static const ota_http_static_cfg_t g_ota_http_default_cfg = {
    U560_BOARD_OTA_SERVER,
    U560_BOARD_OTA_API_KEY,
    AP_PRODUCT_NAME,
    AP_VERSION,
    U560_BOARD_OTA_DEVICE_ID,
    "incremental"
};

static volatile uint8_t s_ota_http_busy = 0u;

typedef struct {
    char request[OTA_HTTP_TX_BUF_SIZE];
    union {
        struct {
            char model_enc[96];
            char version_enc[192];
            char mac_enc[96];
            char api_key_enc[96];
            char types_enc[128];
            char resp[OTA_HTTP_JSON_BUF_MAX];
        } check;
    } data;
} ota_http_work_buf_t;

static ota_http_work_buf_t g_ota_http_work;
static ota_http_update_info_t g_ota_http_last_info;
static uint8_t g_ota_http_has_last_info;

#if OTA_HTTP_HAS_SHA256
typedef struct {
    mbedtls_sha256_context ctx;
    uint8_t inited;
} ota_http_sha256_stream_t;
#endif

static int ota_http_try_enter(const char *op)
{
    int rc = OTA_HTTP_OK;

    taskENTER_CRITICAL();
    if (s_ota_http_busy != 0u) {
        rc = OTA_HTTP_ERR_BUSY;
    } else {
        s_ota_http_busy = 1u;
    }
    taskEXIT_CRITICAL();

    if (rc != OTA_HTTP_OK) {
        OTA_HTTP_LOGE("%s rejected: busy", (op != NULL) ? op : "operation");
    }
    return rc;
}

static void ota_http_exit(void)
{
    taskENTER_CRITICAL();
    s_ota_http_busy = 0u;
    taskEXIT_CRITICAL();
}

static int ota_http_char_ieq(char a, char b)
{
    return tolower((unsigned char)a) == tolower((unsigned char)b);
}

static int ota_http_startswith_icase(const char *s, const char *token)
{
    size_t i;

    if ((s == NULL) || (token == NULL)) {
        return 0;
    }

    for (i = 0u; token[i] != '\0'; i++) {
        if (s[i] == '\0') {
            return 0;
        }
        if (!ota_http_char_ieq(s[i], token[i])) {
            return 0;
        }
    }
    return 1;
}

static int ota_http_is_supported_scheme(const char *url)
{
    return (ota_http_startswith_icase(url, "http://") ||
            ota_http_startswith_icase(url, "https://"));
}

static const char *ota_http_query_sep(const char *url)
{
    size_t len;

    if (url == NULL) {
        return "?";
    }
    len = strlen(url);
    if ((len != 0u) && ((url[len - 1u] == '?') || (url[len - 1u] == '&'))) {
        return "";
    }
    if (strchr(url, '?') != NULL) {
        return "&";
    }
    return "?";
}

static int ota_http_buf_append(char *dst, size_t dst_len, size_t *used, const char *src)
{
    size_t n;

    if ((dst == NULL) || (used == NULL) || (src == NULL) || (*used >= dst_len)) {
        return OTA_HTTP_ERR_PARAM;
    }

    n = strlen(src);
    if (n >= (dst_len - *used)) {
        return OTA_HTTP_ERR_OVERFLOW;
    }

    memcpy(dst + *used, src, n);
    *used += n;
    dst[*used] = '\0';
    return OTA_HTTP_OK;
}

static int ota_http_map_bw_rc(int rc)
{
    switch (rc) {
        case BW_HTTP_OK: return OTA_HTTP_OK;
        case BW_HTTP_ERR_PARAM: return OTA_HTTP_ERR_PARAM;
        case BW_HTTP_ERR_URL: return OTA_HTTP_ERR_URL;
        case BW_HTTP_ERR_RESOLVE: return OTA_HTTP_ERR_RESOLVE;
        case BW_HTTP_ERR_SOCKET: return OTA_HTTP_ERR_SOCKET;
        case BW_HTTP_ERR_CONNECT: return OTA_HTTP_ERR_CONNECT;
        case BW_HTTP_ERR_TLS: return OTA_HTTP_ERR_TLS;
        case BW_HTTP_ERR_TLS_CERT: return OTA_HTTP_ERR_TLS_CERT;
        case BW_HTTP_ERR_SEND: return OTA_HTTP_ERR_SEND;
        case BW_HTTP_ERR_RECV: return OTA_HTTP_ERR_RECV;
        case BW_HTTP_ERR_HTTP_STATUS: return OTA_HTTP_ERR_HTTP_STATUS;
        case BW_HTTP_ERR_ABORTED: return OTA_HTTP_ERR_ABORTED;
        case BW_HTTP_ERR_UNSUPPORTED: return OTA_HTTP_ERR_UNSUPPORTED;
        case BW_HTTP_ERR_OVERFLOW: return OTA_HTTP_ERR_OVERFLOW;
        case BW_HTTP_ERR_NO_MEM: return OTA_HTTP_ERR_NO_MEM;
        default: return OTA_HTTP_ERR_RESPONSE;
    }
}

static int ota_http_url_encode(const char *src, char *dst, size_t dst_len)
{
    static const char *hex = "0123456789ABCDEF";
    size_t i;
    size_t pos = 0u;

    if ((src == NULL) || (dst == NULL) || (dst_len == 0u)) {
        return OTA_HTTP_ERR_PARAM;
    }

    for (i = 0u; src[i] != '\0'; i++) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || (c == '-') || (c == '_') || (c == '.') || (c == '~')) {
            if (pos + 1u >= dst_len) {
                return OTA_HTTP_ERR_OVERFLOW;
            }
            dst[pos++] = (char)c;
        } else {
            if (pos + 3u >= dst_len) {
                return OTA_HTTP_ERR_OVERFLOW;
            }
            dst[pos++] = '%';
            dst[pos++] = hex[(c >> 4) & 0x0Fu];
            dst[pos++] = hex[c & 0x0Fu];
        }
    }

    dst[pos] = '\0';
    return OTA_HTTP_OK;
}

static int ota_http_stricmp_bool(const char *s, uint8_t *out_val)
{
    if ((s == NULL) || (out_val == NULL)) {
        return -1;
    }

    if (ota_http_startswith_icase(s, "true") && !isalpha((unsigned char)s[4])) {
        *out_val = 1u;
        return 0;
    }

    if (ota_http_startswith_icase(s, "false") && !isalpha((unsigned char)s[5])) {
        *out_val = 0u;
        return 0;
    }

    return -1;
}

static int ota_http_json_find_key(const char *json, const char *key, const char **out_pos)
{
    char pattern[64];
    const char *p;

    if ((json == NULL) || (key == NULL) || (out_pos == NULL)) {
        return -1;
    }
    (void)snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    p = strstr(json, pattern);
    if (p == NULL) {
        return -1;
    }
    p += strlen(pattern);
    while ((*p == ' ') || (*p == '\t') || (*p == '\r') || (*p == '\n')) {
        p++;
    }
    if (*p != ':') {
        return -1;
    }
    p++;
    while ((*p == ' ') || (*p == '\t') || (*p == '\r') || (*p == '\n')) {
        p++;
    }
    *out_pos = p;
    return 0;
}

static int ota_http_json_get_string(const char *json, const char *key, char *out, size_t out_len)
{
    const char *p;
    const char *q;
    size_t n;

    if ((out == NULL) || (out_len == 0u)) {
        return -1;
    }
    out[0] = '\0';
    if (ota_http_json_find_key(json, key, &p) != 0) {
        return -1;
    }
    if (*p != '"') {
        return -1;
    }
    p++;
    q = p;
    while ((*q != '\0') && (*q != '"')) {
        q++;
    }
    if (*q != '"') {
        return -1;
    }
    n = (size_t)(q - p);
    if (n >= out_len) {
        n = out_len - 1u;
    }
    memcpy(out, p, n);
    out[n] = '\0';
    return 0;
}

static int ota_http_json_get_int(const char *json, const char *key, int *out)
{
    const char *p;
    char num_buf[16];
    size_t i = 0u;

    if ((json == NULL) || (key == NULL) || (out == NULL)) {
        return -1;
    }
    if (ota_http_json_find_key(json, key, &p) != 0) {
        return -1;
    }
    if ((*p != '-') && !isdigit((unsigned char)*p)) {
        return -1;
    }
    while (((*p == '-') || isdigit((unsigned char)*p)) && (i < sizeof(num_buf) - 1u)) {
        num_buf[i++] = *p++;
    }
    num_buf[i] = '\0';
    *out = atoi(num_buf);
    return 0;
}

static int ota_http_json_get_bool(const char *json, const char *key, uint8_t *out)
{
    const char *p;
    if ((json == NULL) || (key == NULL) || (out == NULL)) {
        return -1;
    }
    if (ota_http_json_find_key(json, key, &p) != 0) {
        return -1;
    }
    return ota_http_stricmp_bool(p, out);
}

static int ota_http_hex_lower(char *dst, size_t dst_len, const uint8_t *src, size_t src_len)
{
    static const char *hex = "0123456789abcdef";
    size_t i;

    if ((dst == NULL) || (src == NULL) || (dst_len < (src_len * 2u + 1u))) {
        return -1;
    }
    for (i = 0u; i < src_len; i++) {
        dst[i * 2u] = hex[(src[i] >> 4) & 0x0Fu];
        dst[i * 2u + 1u] = hex[src[i] & 0x0Fu];
    }
    dst[src_len * 2u] = '\0';
    return 0;
}

#if OTA_HTTP_HAS_SHA256
static int ota_http_sha256_init(ota_http_sha256_stream_t *sha)
{
    int rc;

    if (sha == NULL) {
        return OTA_HTTP_ERR_PARAM;
    }

    memset(sha, 0, sizeof(*sha));
    mbedtls_sha256_init(&sha->ctx);
    rc = mbedtls_sha256_starts(&sha->ctx, 0);
    if (rc != 0) {
        return OTA_HTTP_ERR_SHA256_UNSUPPORTED;
    }
    sha->inited = 1u;
    return OTA_HTTP_OK;
}

static int ota_http_sha256_update(ota_http_sha256_stream_t *sha, const uint8_t *data, uint32_t len)
{
    int rc;

    if ((sha == NULL) || ((data == NULL) && (len != 0u))) {
        return OTA_HTTP_ERR_PARAM;
    }
    if (sha->inited == 0u) {
        return OTA_HTTP_ERR_SHA256_UNSUPPORTED;
    }
    if (len == 0u) {
        return OTA_HTTP_OK;
    }

    rc = mbedtls_sha256_update(&sha->ctx, data, len);
    if (rc != 0) {
        return OTA_HTTP_ERR_SHA256_UNSUPPORTED;
    }
    return OTA_HTTP_OK;
}

static int ota_http_sha256_finish(ota_http_sha256_stream_t *sha,
                                  const char *expected_sha256,
                                  char out_sha256_hex[65])
{
    uint8_t digest[32];
    int rc;
    int i;
    char expect_norm[65];

    if (sha == NULL) {
        return OTA_HTTP_ERR_PARAM;
    }
    if (sha->inited == 0u) {
        return OTA_HTTP_ERR_SHA256_UNSUPPORTED;
    }

    rc = mbedtls_sha256_finish(&sha->ctx, digest);
    mbedtls_sha256_free(&sha->ctx);
    sha->inited = 0u;
    if (rc != 0) {
        return OTA_HTTP_ERR_SHA256_UNSUPPORTED;
    }

    if (out_sha256_hex != NULL) {
        (void)ota_http_hex_lower(out_sha256_hex, 65u, digest, sizeof(digest));
    }

    if ((expected_sha256 != NULL) && (expected_sha256[0] != '\0')) {
        if (strlen(expected_sha256) != 64u) {
            return OTA_HTTP_ERR_SHA256_MISMATCH;
        }
        for (i = 0; i < 64; i++) {
            expect_norm[i] = (char)tolower((unsigned char)expected_sha256[i]);
            if (!isxdigit((unsigned char)expect_norm[i])) {
                return OTA_HTTP_ERR_SHA256_MISMATCH;
            }
        }
        expect_norm[64] = '\0';
        if ((out_sha256_hex == NULL) || (strncmp(expect_norm, out_sha256_hex, 64u) != 0)) {
            return OTA_HTTP_ERR_SHA256_MISMATCH;
        }
    }

    return OTA_HTTP_OK;
}
#endif

typedef struct {
    char *buf;
    size_t buf_len;
    size_t used;
    int ota_rc;
} ota_http_collect_ctx_t;

static int ota_http_collect_cb(const uint8_t *data, uint32_t len, void *user)
{
    ota_http_collect_ctx_t *ctx = (ota_http_collect_ctx_t *)user;

    if ((ctx == NULL) || (ctx->buf == NULL) || ((data == NULL) && (len != 0u))) {
        if (ctx != NULL) {
            ctx->ota_rc = OTA_HTTP_ERR_PARAM;
        }
        return -1;
    }
    if ((ctx->used + (size_t)len) >= ctx->buf_len) {
        ctx->ota_rc = OTA_HTTP_ERR_OVERFLOW;
        return -1;
    }
    if (len != 0u) {
        memcpy(ctx->buf + ctx->used, data, (size_t)len);
        ctx->used += (size_t)len;
    }
    ctx->buf[ctx->used] = '\0';
    return 0;
}

typedef struct {
    ota_http_chunk_cb_t chunk_cb;
    void *chunk_user;
    uint32_t total;
    uint8_t need_sha;
    int ota_rc;
#if OTA_HTTP_HAS_SHA256
    ota_http_sha256_stream_t *sha;
#endif
} ota_http_download_ctx_t;

static int ota_http_download_cb(const uint8_t *data, uint32_t len, void *user)
{
    ota_http_download_ctx_t *ctx = (ota_http_download_ctx_t *)user;

    if ((ctx == NULL) || (ctx->chunk_cb == NULL) || ((data == NULL) && (len != 0u))) {
        if (ctx != NULL) {
            ctx->ota_rc = OTA_HTTP_ERR_PARAM;
        }
        return -1;
    }
    if (len > (0xFFFFFFFFu - ctx->total)) {
        ctx->ota_rc = OTA_HTTP_ERR_OVERFLOW;
        return -1;
    }
    if (ctx->need_sha != 0u) {
#if OTA_HTTP_HAS_SHA256
        ctx->ota_rc = ota_http_sha256_update(ctx->sha, data, len);
        if (ctx->ota_rc != OTA_HTTP_OK) {
            return -1;
        }
#else
        ctx->ota_rc = OTA_HTTP_ERR_SHA256_UNSUPPORTED;
        return -1;
#endif
    }
    if (ctx->chunk_cb(data, len, ctx->chunk_user) != 0) {
        ctx->ota_rc = OTA_HTTP_ERR_ABORTED;
        return -1;
    }
    ctx->total += len;
    return 0;
}

int ota_http_check_update(const char *server_base_url,
                          const char *model,
                          const char *version,
                          const char *mac,
                          const char *api_key,
                          const char *supported_types,
                          ota_http_update_info_t *out_info)
{
    ota_http_work_buf_t *work = &g_ota_http_work;
    char *full_url = work->request;
    char *resp = work->data.check.resp;
    char *model_enc = work->data.check.model_enc;
    char *version_enc = work->data.check.version_enc;
    char *mac_enc = work->data.check.mac_enc;
    char *api_key_enc = work->data.check.api_key_enc;
    char *types_enc = work->data.check.types_enc;
    int http_status = 0;
    int rc;
    int bw_rc;
    int code = 0;
    size_t url_used = 0u;
    uint8_t entered = 0u;
    bw_http_options_t opt;
    bw_http_response_t http_resp;
    ota_http_collect_ctx_t collect;

    if ((server_base_url == NULL) || (model == NULL) || (version == NULL) || (out_info == NULL)) {
        OTA_HTTP_LOGE("check bad param");
        return OTA_HTTP_ERR_PARAM;
    }
    if (!ota_http_is_supported_scheme(server_base_url)) {
        OTA_HTTP_LOGE("check unsupported url=%s", server_base_url);
        return OTA_HTTP_ERR_URL;
    }

    rc = ota_http_try_enter("check");
    if (rc != OTA_HTTP_OK) {
        return rc;
    }
    entered = 1u;
    rc = OTA_HTTP_OK;

    memset(out_info, 0, sizeof(*out_info));
    memset(&g_ota_http_last_info, 0, sizeof(g_ota_http_last_info));
    g_ota_http_has_last_info = 0u;
    out_info->integrity_verification_enabled = 1u;
    memset(resp, 0, sizeof(work->data.check.resp));
    memset(mac_enc, 0, sizeof(work->data.check.mac_enc));
    memset(api_key_enc, 0, sizeof(work->data.check.api_key_enc));
    memset(types_enc, 0, sizeof(work->data.check.types_enc));

    rc = ota_http_url_encode(model, model_enc, sizeof(work->data.check.model_enc));
    if (rc != OTA_HTTP_OK) {
        OTA_HTTP_LOGE("check encode model failed rc=%d", rc);
        goto out;
    }
    rc = ota_http_url_encode(version, version_enc, sizeof(work->data.check.version_enc));
    if (rc != OTA_HTTP_OK) {
        OTA_HTTP_LOGE("check encode version failed rc=%d", rc);
        goto out;
    }
    if ((mac != NULL) && (mac[0] != '\0')) {
        rc = ota_http_url_encode(mac, mac_enc, sizeof(work->data.check.mac_enc));
        if (rc != OTA_HTTP_OK) {
            OTA_HTTP_LOGE("check encode mac failed rc=%d", rc);
            goto out;
        }
    }
    if ((api_key != NULL) && (api_key[0] != '\0')) {
        rc = ota_http_url_encode(api_key, api_key_enc, sizeof(work->data.check.api_key_enc));
        if (rc != OTA_HTTP_OK) {
            OTA_HTTP_LOGE("check encode api_key failed rc=%d", rc);
            goto out;
        }
    }
    if ((supported_types != NULL) && (supported_types[0] != '\0')) {
        rc = ota_http_url_encode(supported_types, types_enc, sizeof(work->data.check.types_enc));
        if (rc != OTA_HTTP_OK) {
            OTA_HTTP_LOGE("check encode supported_types failed rc=%d", rc);
            goto out;
        }
    }

    full_url[0] = '\0';
    rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, server_base_url);
    if (rc == OTA_HTTP_OK) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, ota_http_query_sep(server_base_url));
    }
    if (rc == OTA_HTTP_OK) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, "model=");
    }
    if (rc == OTA_HTTP_OK) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, model_enc);
    }
    if (rc == OTA_HTTP_OK) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, "&version=");
    }
    if (rc == OTA_HTTP_OK) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, version_enc);
    }
    if ((rc == OTA_HTTP_OK) && (mac_enc[0] != '\0')) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, "&mac=");
        if (rc == OTA_HTTP_OK) {
            rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, mac_enc);
        }
    }
    if ((rc == OTA_HTTP_OK) && (api_key_enc[0] != '\0')) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, "&api_key=");
        if (rc == OTA_HTTP_OK) {
            rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, api_key_enc);
        }
    }
    if ((rc == OTA_HTTP_OK) && (types_enc[0] != '\0')) {
        rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, "&supported_firmware_types=");
        if (rc == OTA_HTTP_OK) {
            rc = ota_http_buf_append(full_url, sizeof(work->request), &url_used, types_enc);
        }
    }
    if (rc != OTA_HTTP_OK) {
        OTA_HTTP_LOGE("check build url overflow");
        goto out;
    }

    memset(&opt, 0, sizeof(opt));
    opt.user_agent = "u560-ota-http/0.1";
    opt.ca_mode = OTA_HTTP_CA_MODE;
    opt.timeout_ms = OTA_HTTP_TIMEOUT_MS;
    opt.verify_peer = 1u;
    opt.deliver_body_on_error_status = 1u;

    memset(&http_resp, 0, sizeof(http_resp));
    memset(&collect, 0, sizeof(collect));
    collect.buf = resp;
    collect.buf_len = sizeof(work->data.check.resp);
    collect.ota_rc = OTA_HTTP_OK;

    OTA_HTTP_LOGE("check transport=bw_http url=%s", full_url);
    bw_rc = bw_http_get(full_url, &opt, ota_http_collect_cb, &collect, &http_resp);
    http_status = http_resp.status_code;
    if ((bw_rc != BW_HTTP_OK) && (bw_rc != BW_HTTP_ERR_HTTP_STATUS)) {
        rc = (bw_rc == BW_HTTP_ERR_ABORTED && collect.ota_rc != OTA_HTTP_OK) ?
             collect.ota_rc : ota_http_map_bw_rc(bw_rc);
        OTA_HTTP_LOGE("check request failed rc=%d bw_rc=%d", rc, bw_rc);
        goto out;
    }
    OTA_HTTP_LOGE("check status=%d bytes=%lu https=%u",
                  http_status,
                  (unsigned long)http_resp.body_bytes,
                  (unsigned)http_resp.https);
    OTA_HTTP_LOGE("check response body:\r\n%s", resp);

    if (http_status != 200) {
        OTA_HTTP_LOGE("check http body=%s", resp[0] ? resp : "-");
    }
    if (ota_http_json_get_int(resp, "code", &code) != 0) {
        rc = OTA_HTTP_ERR_JSON;
        OTA_HTTP_LOGE("check parse json failed: code");
        goto out;
    }
    out_info->code = code;

    if (ota_http_json_get_bool(resp, "update", &out_info->update) != 0) {
        rc = OTA_HTTP_ERR_JSON;
        OTA_HTTP_LOGE("check parse json failed: update");
        goto out;
    }
    (void)ota_http_json_get_bool(resp, "force", &out_info->force);
    (void)ota_http_json_get_bool(resp, "integrity_verification_enabled",
                                 &out_info->integrity_verification_enabled);

    (void)ota_http_json_get_string(resp, "latest_version", out_info->latest_version, sizeof(out_info->latest_version));
    (void)ota_http_json_get_string(resp, "firmware_type", out_info->firmware_type, sizeof(out_info->firmware_type));
    (void)ota_http_json_get_string(resp, "msg", out_info->message, sizeof(out_info->message));
    (void)ota_http_json_get_string(resp, "error_code", out_info->error_code, sizeof(out_info->error_code));

    if (out_info->update != 0u) {
        if (ota_http_json_get_string(resp, "firmware_url", out_info->firmware_url, sizeof(out_info->firmware_url)) != 0) {
            rc = OTA_HTTP_ERR_JSON;
            OTA_HTTP_LOGE("check parse json failed: firmware_url");
            goto out;
        }
        if ((out_info->integrity_verification_enabled != 0u) &&
            (ota_http_json_get_string(resp, "sha256", out_info->sha256, sizeof(out_info->sha256)) != 0)) {
            rc = OTA_HTTP_ERR_JSON;
            OTA_HTTP_LOGE("check parse json failed: sha256");
            goto out;
        }
    } else {
        (void)ota_http_json_get_string(resp, "firmware_url", out_info->firmware_url, sizeof(out_info->firmware_url));
        (void)ota_http_json_get_string(resp, "sha256", out_info->sha256, sizeof(out_info->sha256));
    }

    if (http_status != 200) {
        if (out_info->update == 0u) {
            OTA_HTTP_LOGE("check no update http status=%d msg=%s",
                          http_status,
                          out_info->message[0] ? out_info->message : "-");
        } else {
            rc = OTA_HTTP_ERR_HTTP_STATUS;
            OTA_HTTP_LOGE("check http status=%d", http_status);
            goto out;
        }
    }

out:
    if (rc == OTA_HTTP_OK) {
        if (out_info != &g_ota_http_last_info) {
            memcpy(&g_ota_http_last_info, out_info, sizeof(g_ota_http_last_info));
        }
        g_ota_http_has_last_info = 1u;
    }
    if (entered != 0u) {
        ota_http_exit();
    }
    return rc;
}

int ota_http_download_stream(const char *firmware_url,
                             const char *expected_sha256,
                             ota_http_chunk_cb_t chunk_cb,
                             void *chunk_user,
                             uint32_t *out_total_bytes,
                             char out_sha256_hex[65])
{
    int rc;
    int bw_rc;
    uint8_t need_sha = 0u;
    uint8_t entered = 0u;
    bw_http_options_t opt;
    bw_http_response_t http_resp;
    ota_http_download_ctx_t dl_ctx;
#if OTA_HTTP_HAS_SHA256
    ota_http_sha256_stream_t sha;
#endif

    if ((firmware_url == NULL) || (chunk_cb == NULL)) {
        OTA_HTTP_LOGE("pull bad param");
        return OTA_HTTP_ERR_PARAM;
    }
    if (!ota_http_is_supported_scheme(firmware_url)) {
        OTA_HTTP_LOGE("pull unsupported url=%s", firmware_url);
        return OTA_HTTP_ERR_URL;
    }

    rc = ota_http_try_enter("pull");
    if (rc != OTA_HTTP_OK) {
        return rc;
    }
    entered = 1u;
    rc = OTA_HTTP_OK;
    if (((expected_sha256 != NULL) && (expected_sha256[0] != '\0')) ||
        (out_sha256_hex != NULL)) {
        need_sha = 1u;
    }

#if OTA_HTTP_HAS_SHA256
    memset(&sha, 0, sizeof(sha));
#endif
    memset(&dl_ctx, 0, sizeof(dl_ctx));
    memset(&http_resp, 0, sizeof(http_resp));
    if (out_sha256_hex != NULL) {
        out_sha256_hex[0] = '\0';
    }

    if (need_sha != 0u) {
#if OTA_HTTP_HAS_SHA256
        rc = ota_http_sha256_init(&sha);
        if (rc != OTA_HTTP_OK) {
            OTA_HTTP_LOGE("pull sha256 init failed rc=%d", rc);
            goto out;
        }
#else
        rc = OTA_HTTP_ERR_SHA256_UNSUPPORTED;
        OTA_HTTP_LOGE("pull sha256 unsupported by current mbedtls profile");
        goto out;
#endif
    }

    memset(&opt, 0, sizeof(opt));
    opt.user_agent = "u560-ota-http/0.1";
    opt.ca_mode = OTA_HTTP_CA_MODE;
    opt.timeout_ms = OTA_HTTP_TIMEOUT_MS;
    opt.verify_peer = 1u;
    opt.deliver_body_on_error_status = 0u;

    dl_ctx.chunk_cb = chunk_cb;
    dl_ctx.chunk_user = chunk_user;
    dl_ctx.need_sha = need_sha;
    dl_ctx.ota_rc = OTA_HTTP_OK;
#if OTA_HTTP_HAS_SHA256
    dl_ctx.sha = &sha;
#endif

    OTA_HTTP_LOGE("pull transport=bw_http url=%s", firmware_url);
    bw_rc = bw_http_get(firmware_url, &opt, ota_http_download_cb, &dl_ctx, &http_resp);
    if (bw_rc != BW_HTTP_OK) {
        rc = (bw_rc == BW_HTTP_ERR_ABORTED && dl_ctx.ota_rc != OTA_HTTP_OK) ?
             dl_ctx.ota_rc : ota_http_map_bw_rc(bw_rc);
        OTA_HTTP_LOGE("pull request failed rc=%d bw_rc=%d status=%d", rc, bw_rc, http_resp.status_code);
        goto out;
    }
    OTA_HTTP_LOGE("pull status=%d bytes=%lu https=%u",
                  http_resp.status_code,
                  (unsigned long)http_resp.body_bytes,
                  (unsigned)http_resp.https);

    if (need_sha != 0u) {
#if OTA_HTTP_HAS_SHA256
        rc = ota_http_sha256_finish(&sha, expected_sha256, out_sha256_hex);
        if (rc != OTA_HTTP_OK) {
            OTA_HTTP_LOGE("pull sha256 verify failed rc=%d expected=%s actual=%s",
                          rc,
                          ((expected_sha256 != NULL) && (expected_sha256[0] != '\0')) ? expected_sha256 : "-",
                          ((out_sha256_hex != NULL) && (out_sha256_hex[0] != '\0')) ? out_sha256_hex : "-");
            goto out;
        }
        OTA_HTTP_LOGE("pull sha256 verify ok expected=%s actual=%s",
                      ((expected_sha256 != NULL) && (expected_sha256[0] != '\0')) ? expected_sha256 : "-",
                      ((out_sha256_hex != NULL) && (out_sha256_hex[0] != '\0')) ? out_sha256_hex : "-");
#endif
    }

    if (out_total_bytes != NULL) {
        *out_total_bytes = dl_ctx.total;
    }

out:
#if OTA_HTTP_HAS_SHA256
    if ((need_sha != 0u) && (rc != OTA_HTTP_OK) && (sha.inited != 0u)) {
        mbedtls_sha256_free(&sha.ctx);
        sha.inited = 0u;
    }
#endif
    if (entered != 0u) {
        ota_http_exit();
    }
    return rc;
}

static int ota_http_firmware_type_is_diff(const char *firmware_type)
{
    return (firmware_type != NULL) &&
           ((strcmp(firmware_type, "diff") == 0) ||
            (strcmp(firmware_type, "incremental") == 0));
}

int ota_http_download_update_stream(const ota_http_update_info_t *update_info,
                                    ota_http_chunk_cb_t chunk_cb,
                                    void *chunk_user,
                                    uint32_t *out_total_bytes,
                                    char out_sha256_hex[65])
{
    const char *expected_sha256 = NULL;
    char calc_sha256_hex[65];
    char *sha256_hex = out_sha256_hex;

    memset(calc_sha256_hex, 0, sizeof(calc_sha256_hex));

    if ((update_info == NULL) || (chunk_cb == NULL) ||
        (update_info->firmware_url[0] == '\0')) {
        OTA_HTTP_LOGE("pull update bad param");
        return OTA_HTTP_ERR_PARAM;
    }
    if (!ota_http_firmware_type_is_diff(update_info->firmware_type)) {
        OTA_HTTP_LOGE("pull update unsupported firmware_type=%s",
                      update_info->firmware_type[0] ? update_info->firmware_type : "-");
        return OTA_HTTP_ERR_UNSUPPORTED;
    }

    if ((update_info->sha256[0] != '\0') &&
        (update_info->integrity_verification_enabled != 0u)) {
        expected_sha256 = update_info->sha256;
        if (sha256_hex == NULL) {
            sha256_hex = calc_sha256_hex;
        }
    }

    OTA_HTTP_LOGE("pull update url=%s type=%s verify=%s",
                  update_info->firmware_url,
                  update_info->firmware_type[0] ? update_info->firmware_type : "-",
                  (expected_sha256 != NULL) ? "on" : "off");

    return ota_http_download_stream(update_info->firmware_url,
                                    expected_sha256,
                                    chunk_cb,
                                    chunk_user,
                                    out_total_bytes,
                                    sha256_hex);
}

int ota_http_last_update_ready_to_download(void)
{
    if (g_ota_http_has_last_info == 0u) {
        OTA_HTTP_LOGE("pull last update missing cached info");
        return OTA_HTTP_ERR_PARAM;
    }
    if (g_ota_http_last_info.update == 0u) {
        OTA_HTTP_LOGE("pull last update no update");
        return 1;
    }
    if (g_ota_http_last_info.firmware_url[0] == '\0') {
        OTA_HTTP_LOGE("pull last update missing firmware_url");
        return OTA_HTTP_ERR_PARAM;
    }
    if (!ota_http_firmware_type_is_diff(g_ota_http_last_info.firmware_type)) {
        OTA_HTTP_LOGE("pull last update unsupported firmware_type=%s",
                      g_ota_http_last_info.firmware_type[0] ? g_ota_http_last_info.firmware_type : "-");
        return OTA_HTTP_ERR_UNSUPPORTED;
    }
    return OTA_HTTP_OK;
}

const ota_http_static_cfg_t *ota_http_get_default_cfg(void)
{
    return &g_ota_http_default_cfg;
}

int ota_http_check_update_default(ota_http_update_info_t *out_info)
{
    return ota_http_check_update(g_ota_http_default_cfg.server_url,
                                 g_ota_http_default_cfg.model,
                                 g_ota_http_default_cfg.version,
                                 g_ota_http_default_cfg.mac,
                                 g_ota_http_default_cfg.api_key,
                                 g_ota_http_default_cfg.supported_firmware_types,
                                 out_info);
}

int ota_http_check_update_default_cached(void)
{
    int rc;

    memset(&g_ota_http_last_info, 0, sizeof(g_ota_http_last_info));
    g_ota_http_has_last_info = 0u;
    rc = ota_http_check_update_default(&g_ota_http_last_info);
    if (rc == OTA_HTTP_OK) {
        g_ota_http_has_last_info = 1u;
    }
    return rc;
}

const ota_http_update_info_t *ota_http_get_last_update_info(void)
{
    return (g_ota_http_has_last_info != 0u) ? &g_ota_http_last_info : NULL;
}

const char *ota_http_errstr(int rc)
{
    switch (rc) {
        case OTA_HTTP_OK: return "ok";
        case OTA_HTTP_ERR_PARAM: return "bad parameter";
        case OTA_HTTP_ERR_URL: return "unsupported or invalid URL";
        case OTA_HTTP_ERR_RESOLVE: return "dns resolve failed";
        case OTA_HTTP_ERR_SOCKET: return "socket failed";
        case OTA_HTTP_ERR_CONNECT: return "connect failed";
        case OTA_HTTP_ERR_SEND: return "send failed";
        case OTA_HTTP_ERR_RECV: return "recv failed";
        case OTA_HTTP_ERR_RESPONSE: return "bad http response";
        case OTA_HTTP_ERR_JSON: return "json parse failed";
        case OTA_HTTP_ERR_HTTP_STATUS: return "http status not 200";
        case OTA_HTTP_ERR_SHA256_UNSUPPORTED: return "sha256 unavailable in current mbedtls profile";
        case OTA_HTTP_ERR_SHA256_MISMATCH: return "sha256 mismatch";
        case OTA_HTTP_ERR_ABORTED: return "aborted by callback";
        case OTA_HTTP_ERR_BUSY: return "ota http is busy";
        case OTA_HTTP_ERR_UNSUPPORTED: return "unsupported response feature";
        case OTA_HTTP_ERR_OVERFLOW: return "buffer overflow";
        case OTA_HTTP_ERR_TLS: return "tls failed";
        case OTA_HTTP_ERR_TLS_CERT: return "tls certificate failed";
        case OTA_HTTP_ERR_NO_MEM: return "out of memory";
        default: return "unknown";
    }
}
