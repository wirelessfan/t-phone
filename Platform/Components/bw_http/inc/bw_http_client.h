/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_http_client.h
Description : HTTP client requests and response handling.
History:
***************************************************************************/

#ifndef BW_HTTP_CLIENT_H
#define BW_HTTP_CLIENT_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    BW_HTTP_LOG_ERROR = 0,
    BW_HTTP_LOG_WARNING = 1,
    BW_HTTP_LOG_LOW = 2,
    BW_HTTP_LOG_INFO = 3,
    BW_HTTP_LOG_DEBUG = 4,
} bw_http_log_level_t;

typedef enum {
    BW_HTTP_OK = 0,
    BW_HTTP_ERR_PARAM = -1,
    BW_HTTP_ERR_URL = -2,
    BW_HTTP_ERR_RESOLVE = -3,
    BW_HTTP_ERR_SOCKET = -4,
    BW_HTTP_ERR_CONNECT = -5,
    BW_HTTP_ERR_TLS = -6,
    BW_HTTP_ERR_TLS_CERT = -7,
    BW_HTTP_ERR_SEND = -8,
    BW_HTTP_ERR_RECV = -9,
    BW_HTTP_ERR_HTTP_STATUS = -10,
    BW_HTTP_ERR_ABORTED = -11,
    BW_HTTP_ERR_UNSUPPORTED = -12,
    BW_HTTP_ERR_OVERFLOW = -13,
    BW_HTTP_ERR_NO_MEM = -14,
    BW_HTTP_ERR_TIMEOUT = -15,
} bw_http_result_t;

typedef struct {
    int status_code;
    uint32_t content_length;
    uint32_t body_bytes;
    uint8_t chunked;
    uint8_t https;
} bw_http_response_t;

typedef int (*bw_http_body_cb_t)(const uint8_t *data, uint32_t len, void *user);

typedef enum {
    BW_HTTP_CA_PRIVATE = 0,
    BW_HTTP_CA_PUBLIC = 1,
} bw_http_ca_mode_t;

typedef struct {
    const char *user_agent;
    const char *content_type;
    const unsigned char *ca_cert_der;
    size_t ca_cert_len;
    bw_http_ca_mode_t ca_mode;
    const char *client_cert_pem;
    size_t client_cert_len;
    const char *client_key_pem;
    size_t client_key_len;
    uint16_t timeout_ms;
    uint8_t verify_peer;
    /* Non-zero lets callers collect an error response body before returning BW_HTTP_ERR_HTTP_STATUS. */
    uint8_t deliver_body_on_error_status;
} bw_http_options_t;

void bw_http_set_log_level(bw_http_log_level_t level);
bw_http_log_level_t bw_http_get_log_level(void);

const char *bw_http_errstr(int rc);

const unsigned char *bw_http_default_ca_der(void);
size_t bw_http_default_ca_der_len(void);
const unsigned char *bw_http_private_ca_der(void);
size_t bw_http_private_ca_der_len(void);
const unsigned char *bw_http_public_ca_der(void);
size_t bw_http_public_ca_der_len(void);

int bw_http_get(const char *url,
                const bw_http_options_t *opt,
                bw_http_body_cb_t body_cb,
                void *body_user,
                bw_http_response_t *resp);

int bw_http_post(const char *url,
                 const bw_http_options_t *opt,
                 const uint8_t *body,
                 size_t body_len,
                 bw_http_body_cb_t body_cb,
                 void *body_user,
                 bw_http_response_t *resp);

/* Plain HTTP. timeout_ms bounds DNS, connect, send and response together.
 * cancelled must be a nonblocking flag check, including under the TCP/IP lock. */
int bw_http_post_interruptible(const char *url, const bw_http_options_t *opt,
                               const uint8_t *body, size_t body_len,
                               bw_http_body_cb_t body_cb, void *user, bw_http_response_t *resp,
                               int (*cancelled)(void));

#endif /* BW_HTTP_CLIENT_H */
