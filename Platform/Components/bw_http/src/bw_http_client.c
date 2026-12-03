/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_http_client.c
Description : HTTP client requests and response handling.
History:
***************************************************************************/

#include "bw_http_client.h"

#include "basic_io.h"

#include "FreeRTOS.h"

#include "lwip/netdb.h"
#include "lwip/dns.h"
#include "lwip/tcpip.h"
#include "lwip/sockets.h"

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/pk.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BW_HTTP_DEFAULT_TIMEOUT_MS 10000u
#define BW_HTTP_DEFAULT_USER_AGENT  "u560-bw-http/1.0"
#define BW_HTTP_HOST_MAX            128u
#define BW_HTTP_PATH_MAX            512u
#define BW_HTTP_HEADER_MAX          1024u
#define BW_HTTP_RX_MAX              2048u
#define BW_HTTP_PORT_TEXT_MAX       8u

typedef struct {
    char scheme[6];
    char host[BW_HTTP_HOST_MAX];
    char path[BW_HTTP_PATH_MAX];
    uint16_t port;
} bw_http_url_t;

typedef struct {
    int fd;
    int https;
    const bw_http_options_t *opt;
    int (*cancelled)(void);
    uint32_t started_ms;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_config ssl_conf;
    mbedtls_ssl_context ssl;
    mbedtls_x509_crt ca;
    mbedtls_x509_crt client_crt;
    mbedtls_pk_context client_key;
    uint8_t ssl_ready;
    uint8_t ca_ready;
    uint8_t client_crt_ready;
    uint8_t client_key_ready;
} bw_http_conn_t;

typedef struct {
    uint8_t rx[BW_HTTP_RX_MAX];
    char header[BW_HTTP_HEADER_MAX];
} bw_http_rx_ctx_t;

static volatile bw_http_log_level_t s_bw_http_log_level = BW_HTTP_LOG_LOW;

static const bw_http_options_t s_bw_http_default_opt = {
    .user_agent = BW_HTTP_DEFAULT_USER_AGENT,
    .content_type = "application/octet-stream",
    .ca_cert_der = NULL,
    .ca_cert_len = 0u,
    .ca_mode = BW_HTTP_CA_PRIVATE,
    .client_cert_pem = NULL,
    .client_cert_len = 0u,
    .client_key_pem = NULL,
    .client_key_len = 0u,
    .timeout_ms = BW_HTTP_DEFAULT_TIMEOUT_MS,
    .verify_peer = 1u,
    .deliver_body_on_error_status = 0u,
};

static int bw_http_char_ieq(char a, char b)
{
    return tolower((unsigned char)a) == tolower((unsigned char)b);
}

static int bw_http_startswith_icase(const char *s, const char *token)
{
    size_t i;

    if ((s == NULL) || (token == NULL)) {
        return 0;
    }
    for (i = 0u; token[i] != '\0'; i++) {
        if (s[i] == '\0') {
            return 0;
        }
        if (!bw_http_char_ieq(s[i], token[i])) {
            return 0;
        }
    }
    return 1;
}

static const char *bw_http_stristr(const char *haystack, const char *needle)
{
    size_t needle_len;
    const char *p;
    size_t i;

    if ((haystack == NULL) || (needle == NULL)) {
        return NULL;
    }
    needle_len = strlen(needle);
    if (needle_len == 0u) {
        return haystack;
    }
    for (p = haystack; *p != '\0'; p++) {
        for (i = 0u; i < needle_len; i++) {
            if (p[i] == '\0') {
                return NULL;
            }
            if (!bw_http_char_ieq(p[i], needle[i])) {
                break;
            }
        }
        if (i == needle_len) {
            return p;
        }
    }
    return NULL;
}

static int bw_http_append_str(char *dst, size_t dst_len, size_t *used, const char *src)
{
    size_t n;

    if ((dst == NULL) || (used == NULL) || (src == NULL) || (*used >= dst_len)) {
        return BW_HTTP_ERR_PARAM;
    }
    n = strlen(src);
    if (n >= (dst_len - *used)) {
        return BW_HTTP_ERR_OVERFLOW;
    }
    memcpy(dst + *used, src, n);
    *used += n;
    dst[*used] = '\0';
    return BW_HTTP_OK;
}

static int bw_http_parse_url(const char *url, bw_http_url_t *out)
{
    const char *p;
    const char *host_begin;
    const char *host_end;
    const char *path_begin;
    const char *colon;
    size_t host_len;
    size_t path_len;
    char port_buf[BW_HTTP_PORT_TEXT_MAX];
    unsigned long port_ul;

    if ((url == NULL) || (out == NULL)) {
        return BW_HTTP_ERR_PARAM;
    }

    memset(out, 0, sizeof(*out));

    if (bw_http_startswith_icase(url, "http://")) {
        strcpy(out->scheme, "http");
        out->port = 80u;
        p = url + 7;
    } else if (bw_http_startswith_icase(url, "https://")) {
        strcpy(out->scheme, "https");
        out->port = 443u;
        p = url + 8;
    } else {
        return BW_HTTP_ERR_URL;
    }

    host_begin = p;
    while ((*p != '\0') && (*p != '/') && (*p != '?')) {
        p++;
    }
    host_end = p;
    path_begin = (*p == '/') ? p : ((*p == '?') ? p : "/");

    colon = NULL;
    for (p = host_begin; p < host_end; p++) {
        if (*p == ':') {
            colon = p;
            break;
        }
    }

    host_len = (colon != NULL) ? (size_t)(colon - host_begin) : (size_t)(host_end - host_begin);
    if ((host_len == 0u) || (host_len >= sizeof(out->host))) {
        return BW_HTTP_ERR_URL;
    }
    memcpy(out->host, host_begin, host_len);
    out->host[host_len] = '\0';

    if (colon != NULL) {
        size_t port_len = (size_t)(host_end - colon - 1);
        if ((port_len == 0u) || (port_len >= sizeof(port_buf))) {
            return BW_HTTP_ERR_URL;
        }
        memcpy(port_buf, colon + 1, port_len);
        port_buf[port_len] = '\0';
        port_ul = strtoul(port_buf, NULL, 10);
        if ((port_ul == 0ul) || (port_ul > 65535ul)) {
            return BW_HTTP_ERR_URL;
        }
        out->port = (uint16_t)port_ul;
    }

    path_len = strlen(path_begin);
    if (*path_begin == '?') {
        if ((path_len + 1u) >= sizeof(out->path)) {
            return BW_HTTP_ERR_URL;
        }
        out->path[0] = '/';
        memcpy(out->path + 1u, path_begin, path_len + 1u);
        return BW_HTTP_OK;
    }
    if (path_len >= sizeof(out->path)) {
        return BW_HTTP_ERR_URL;
    }
    memcpy(out->path, path_begin, path_len + 1u);
    return BW_HTTP_OK;
}

static const bw_http_options_t *bw_http_effective_opt(const bw_http_options_t *opt)
{
    return (opt != NULL) ? opt : &s_bw_http_default_opt;
}

static const unsigned char *bw_http_select_ca_der(const bw_http_options_t *opt)
{
    if (opt->ca_cert_der != NULL) {
        return opt->ca_cert_der;
    }
    if (opt->ca_mode == BW_HTTP_CA_PUBLIC) {
        return bw_http_public_ca_der();
    }
    return bw_http_private_ca_der();
}

static size_t bw_http_select_ca_der_len(const bw_http_options_t *opt)
{
    if (opt->ca_cert_der != NULL) {
        return opt->ca_cert_len;
    }
    if (opt->ca_mode == BW_HTTP_CA_PUBLIC) {
        return bw_http_public_ca_der_len();
    }
    return bw_http_private_ca_der_len();
}

static bw_http_log_level_t bw_http_clamp_log_level(bw_http_log_level_t level)
{
    if (level < BW_HTTP_LOG_ERROR) {
        return BW_HTTP_LOG_ERROR;
    }
    if (level > BW_HTTP_LOG_DEBUG) {
        return BW_HTTP_LOG_DEBUG;
    }
    return level;
}

void bw_http_set_log_level(bw_http_log_level_t level)
{
    s_bw_http_log_level = bw_http_clamp_log_level(level);
}

bw_http_log_level_t bw_http_get_log_level(void)
{
    return bw_http_clamp_log_level(s_bw_http_log_level);
}

#define BW_HTTP_LOG_IMPL(level, tag, fmt, ...) do {                                      \
    if (bw_http_get_log_level() >= (level)) {                                            \
        io_printf("[bw_http][%s] " fmt "\r\n", tag, ##__VA_ARGS__);                     \
    }                                                                                    \
} while (0)

#define BW_HTTP_LOGE(fmt, ...) BW_HTTP_LOG_IMPL(BW_HTTP_LOG_ERROR, "E", fmt, ##__VA_ARGS__)
#define BW_HTTP_LOGW(fmt, ...) BW_HTTP_LOG_IMPL(BW_HTTP_LOG_WARNING, "W", fmt, ##__VA_ARGS__)
#define BW_HTTP_LOGL(fmt, ...) BW_HTTP_LOG_IMPL(BW_HTTP_LOG_LOW, "L", fmt, ##__VA_ARGS__)
#define BW_HTTP_LOGI(fmt, ...) BW_HTTP_LOG_IMPL(BW_HTTP_LOG_INFO, "I", fmt, ##__VA_ARGS__)
#define BW_HTTP_LOGD(fmt, ...) BW_HTTP_LOG_IMPL(BW_HTTP_LOG_DEBUG, "D", fmt, ##__VA_ARGS__)

static int bw_http_header_content_length(const char *header, uint32_t *out_len)
{
    const char *p;
    const char *line_end;
    const char *q;
    unsigned long value;

    if ((header == NULL) || (out_len == NULL)) {
        return BW_HTTP_ERR_PARAM;
    }

    p = bw_http_stristr(header, "content-length:");
    if (p == NULL) {
        return BW_HTTP_ERR_UNSUPPORTED;
    }
    line_end = strstr(p, "\r\n");
    if (line_end == NULL) {
        line_end = p + strlen(p);
    }
    q = p + strlen("content-length:");
    while ((q < line_end) && ((*q == ' ') || (*q == '\t'))) {
        q++;
    }
    if ((q >= line_end) || (*q < '0') || (*q > '9')) {
        return BW_HTTP_ERR_UNSUPPORTED;
    }
    value = strtoul(q, NULL, 10);
    if (value > 0xFFFFFFFFUL) {
        return BW_HTTP_ERR_OVERFLOW;
    }
    *out_len = (uint32_t)value;
    return BW_HTTP_OK;
}

static int bw_http_header_is_chunked(const char *header)
{
    const char *p = header;

    while ((p = bw_http_stristr(p, "transfer-encoding:")) != NULL) {
        const char *line_end = strstr(p, "\r\n");
        const char *q = bw_http_stristr(p, "chunked");
        if (line_end == NULL) {
            line_end = p + strlen(p);
        }
        if ((q != NULL) && (q < line_end)) {
            return 1;
        }
        p = line_end;
    }
    return 0;
}

static int bw_http_read_status_line(const char *header, int *status_code)
{
    const char *p;
    char *end;
    unsigned long code;

    if ((header == NULL) || (status_code == NULL)) {
        return BW_HTTP_ERR_PARAM;
    }

    if (!(bw_http_startswith_icase(header, "HTTP/1.0 ") || bw_http_startswith_icase(header, "HTTP/1.1 "))) {
        return BW_HTTP_ERR_HTTP_STATUS;
    }

    p = header + 9;
    code = strtoul(p, &end, 10);
    if (end == p) {
        return BW_HTTP_ERR_HTTP_STATUS;
    }
    *status_code = (int)code;
    return BW_HTTP_OK;
}

static int bw_http_socket_send(void *ctx, const unsigned char *buf, size_t len)
{
    int fd;
    int ret;

    if ((ctx == NULL) || (buf == NULL)) {
        return -1;
    }

    fd = *(int *)ctx;
    ret = lwip_send(fd, buf, len, 0);
    if (ret >= 0) {
        return ret;
    }
    if ((errno == EAGAIN) || (errno == EWOULDBLOCK)) {
        return MBEDTLS_ERR_SSL_WANT_WRITE;
    }
    return -1;
}

static int bw_http_socket_recv(void *ctx, unsigned char *buf, size_t len)
{
    int fd;
    int ret;

    if ((ctx == NULL) || (buf == NULL)) {
        return -1;
    }

    fd = *(int *)ctx;
    ret = lwip_recv(fd, buf, len, 0);
    if (ret > 0) {
        return ret;
    }
    if (ret == 0) {
        return MBEDTLS_ERR_SSL_CONN_EOF;
    }
    if ((errno == EAGAIN) || (errno == EWOULDBLOCK)) {
        BW_HTTP_LOGW("tls socket recv timeout fd=%d len=%lu errno=%d; retrying",
                     fd, (unsigned long)len, errno);
        return MBEDTLS_ERR_SSL_WANT_READ;
    }
    return -1;
}

#define BW_HTTP_POLL_MS 100u

static int bw_http_check_request(const bw_http_conn_t *conn, uint32_t *wait_ms)
{
    if (conn->cancelled()) return BW_HTTP_ERR_ABORTED;
    uint32_t elapsed = sys_now() - conn->started_ms;
    if (elapsed >= conn->opt->timeout_ms) return BW_HTTP_ERR_TIMEOUT;
    if (wait_ms != NULL) {
        uint32_t left = conn->opt->timeout_ms - elapsed;
        *wait_ms = left < BW_HTTP_POLL_MS ? left : BW_HTTP_POLL_MS;
    }
    return BW_HTTP_OK;
}

typedef struct {
    ip_addr_t address;
    err_t result;
    int abandoned;
} bw_http_dns_t;

/* lwIP owns the outstanding callback after the caller times out. */
static void bw_http_dns_found(const char *name, const ip_addr_t *addr, void *arg)
{
    bw_http_dns_t *dns = arg;
    (void)name;
    if (dns->abandoned) {
        vPortFree(dns);
        return;
    }
    if (addr != NULL) dns->address = *addr;
    dns->result = addr != NULL ? ERR_OK : ERR_VAL;
}

static int bw_http_resolve_interruptible(const bw_http_conn_t *conn, const char *host,
                                         struct in_addr *address)
{
    bw_http_dns_t *dns = pvPortMalloc(sizeof(*dns));
    if (dns == NULL) return BW_HTTP_ERR_NO_MEM;
    dns->abandoned = 0;
    LOCK_TCPIP_CORE();
    int rc = bw_http_check_request(conn, NULL);
    if (rc < 0) {
        UNLOCK_TCPIP_CORE();
        vPortFree(dns);
        return rc;
    }
    dns->result = dns_gethostbyname_addrtype(host, &dns->address, bw_http_dns_found, dns,
                                             LWIP_DNS_ADDRTYPE_IPV4);
    while (dns->result == ERR_INPROGRESS) {
        uint32_t wait_ms;
        rc = bw_http_check_request(conn, &wait_ms);
        if (rc < 0) {
            dns->abandoned = 1;
            UNLOCK_TCPIP_CORE();
            return rc;
        }
        UNLOCK_TCPIP_CORE();
        sys_msleep(wait_ms);
        LOCK_TCPIP_CORE();
    }
    rc = dns->result == ERR_OK ? BW_HTTP_OK : BW_HTTP_ERR_RESOLVE;
    if (rc == BW_HTTP_OK) address->s_addr = ip4_addr_get_u32(ip_2_ip4(&dns->address));
    UNLOCK_TCPIP_CORE();
    vPortFree(dns);
    return rc;
}

static int bw_http_wait_socket(const bw_http_conn_t *conn, int fd, int writing)
{
    for (;;) {
        uint32_t wait_ms;
        int rc = bw_http_check_request(conn, &wait_ms);
        if (rc < 0) return rc;
        fd_set ready, errors;
        FD_ZERO(&ready);
        FD_SET(fd, &ready);
        errors = ready;
        struct timeval wait = { 0, wait_ms * 1000u };
        rc = lwip_select(fd + 1, writing ? NULL : &ready, writing ? &ready : NULL, &errors, &wait);
        if (rc < 0) return BW_HTTP_ERR_SOCKET;
        if (rc > 0) return bw_http_check_request(conn, NULL);
    }
}

static int bw_http_connect_interruptible(const bw_http_conn_t *conn, const bw_http_url_t *url)
{
    struct sockaddr_in peer = {0};
    peer.sin_family = AF_INET;
    peer.sin_port = lwip_htons(url->port);
    int rc = bw_http_resolve_interruptible(conn, url->host, &peer.sin_addr);
    if (rc < 0) return rc;
    rc = bw_http_check_request(conn, NULL);
    if (rc < 0) return rc;
    int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return BW_HTTP_ERR_SOCKET;
    unsigned long nonblocking = 1;
    int close_ms = BW_HTTP_POLL_MS;
    if (lwip_ioctl(fd, FIONBIO, &nonblocking) != 0 ||
        lwip_setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &close_ms, sizeof(close_ms)) != 0) {
        rc = BW_HTTP_ERR_SOCKET;
    } else if (lwip_connect(fd, (struct sockaddr *)&peer, sizeof(peer)) != 0) {
        rc = errno == EINPROGRESS ? bw_http_wait_socket(conn, fd, 1) : BW_HTTP_ERR_CONNECT;
        if (rc == BW_HTTP_OK) {
            int error = 0;
            socklen_t len = sizeof(error);
            if (lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &len) != 0 || error != 0)
                rc = BW_HTTP_ERR_CONNECT;
        }
    }
    if (rc == BW_HTTP_OK) return fd;
    lwip_close(fd);
    return rc;
}

static int bw_http_connect_socket(const bw_http_url_t *url, int timeout_ms)
{
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    struct addrinfo *it;
    int fd = -1;
    int rc;
    int had_socket_error = 0;
    char port_text[BW_HTTP_PORT_TEXT_MAX];

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    (void)snprintf(port_text, sizeof(port_text), "%u", (unsigned)url->port);

    rc = lwip_getaddrinfo(url->host, port_text, &hints, &res);
    if ((rc != 0) || (res == NULL)) {
        BW_HTTP_LOGL("resolve failed host=%s port=%u", url->host, (unsigned)url->port);
        return BW_HTTP_ERR_RESOLVE;
    }

    for (it = res; it != NULL; it = it->ai_next) {
        fd = lwip_socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) {
            BW_HTTP_LOGE("socket failed family=%d errno=%d", it->ai_family, errno);
            had_socket_error = 1;
            continue;
        }
        (void)lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout_ms, sizeof(timeout_ms));
        (void)lwip_setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout_ms, sizeof(timeout_ms));
        if (lwip_connect(fd, it->ai_addr, it->ai_addrlen) == 0) {
            BW_HTTP_LOGL("connect ok host=%s port=%u family=%d", url->host, (unsigned)url->port, it->ai_family);
            break;
        }
        BW_HTTP_LOGE("connect failed family=%d errno=%d", it->ai_family, errno);
        lwip_close(fd);
        fd = -1;
    }

    lwip_freeaddrinfo(res);

    if (fd < 0) {
        BW_HTTP_LOGL("connect failed host=%s port=%u", url->host, (unsigned)url->port);
        return had_socket_error ? BW_HTTP_ERR_SOCKET : BW_HTTP_ERR_CONNECT;
    }
    return fd;
}

static int bw_http_tls_setup(bw_http_conn_t *conn, const bw_http_url_t *url, const bw_http_options_t *opt)
{
    int ret;
    const unsigned char *ca_der;
    size_t ca_der_len;
    const char *client_cert_pem;
    size_t client_cert_len;
    const char *client_key_pem;
    size_t client_key_len;
    const char *pers = "u560_bw_http";
    int verify_peer;

    verify_peer = (opt->verify_peer != 0u);
    ca_der = bw_http_select_ca_der(opt);
    ca_der_len = bw_http_select_ca_der_len(opt);
    client_cert_pem = opt->client_cert_pem;
    client_cert_len = opt->client_cert_len;
    client_key_pem = opt->client_key_pem;
    client_key_len = opt->client_key_len;

    mbedtls_entropy_init(&conn->entropy);
    mbedtls_ctr_drbg_init(&conn->ctr_drbg);
    mbedtls_ssl_config_init(&conn->ssl_conf);
    mbedtls_ssl_init(&conn->ssl);
    mbedtls_x509_crt_init(&conn->ca);
    mbedtls_x509_crt_init(&conn->client_crt);
    mbedtls_pk_init(&conn->client_key);

    ret = mbedtls_ctr_drbg_seed(&conn->ctr_drbg,
                                mbedtls_entropy_func,
                                &conn->entropy,
                                (const unsigned char *)pers,
                                strlen(pers));
    if (ret != 0) {
        BW_HTTP_LOGE("ctr_drbg_seed failed ret=%d", ret);
        return BW_HTTP_ERR_TLS;
    }

    ret = mbedtls_ssl_config_defaults(&conn->ssl_conf,
                                      MBEDTLS_SSL_IS_CLIENT,
                                      MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) {
        BW_HTTP_LOGE("ssl_config_defaults failed ret=%d", ret);
        return BW_HTTP_ERR_TLS;
    }

    if (verify_peer) {
        if ((ca_der == NULL) || (ca_der_len == 0u)) {
            BW_HTTP_LOGE("%s ca der missing",
                          (opt->ca_mode == BW_HTTP_CA_PUBLIC) ? "public" : "private");
            return BW_HTTP_ERR_TLS_CERT;
        }
        ret = mbedtls_x509_crt_parse_der(&conn->ca, ca_der, ca_der_len);
        if (ret != 0) {
            BW_HTTP_LOGE("ca der parse failed ret=%d", ret);
            return BW_HTTP_ERR_TLS_CERT;
        }
        conn->ca_ready = 1u;
        mbedtls_ssl_conf_ca_chain(&conn->ssl_conf, &conn->ca, NULL);
        mbedtls_ssl_conf_authmode(&conn->ssl_conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    } else {
        BW_HTTP_LOGW("peer verification disabled for url=%s", url->host);
        mbedtls_ssl_conf_authmode(&conn->ssl_conf, MBEDTLS_SSL_VERIFY_NONE);
    }

    if ((client_cert_pem != NULL) && (client_key_pem != NULL) &&
        (client_cert_len != 0u) && (client_key_len != 0u)) {
        ret = mbedtls_x509_crt_parse(&conn->client_crt,
                                     (const unsigned char *)client_cert_pem,
                                     client_cert_len + 1u);
        if (ret != 0) {
            BW_HTTP_LOGE("client cert parse failed ret=%d", ret);
            return BW_HTTP_ERR_TLS_CERT;
        }
        conn->client_crt_ready = 1u;

        ret = mbedtls_pk_parse_key(&conn->client_key,
                                   (const unsigned char *)client_key_pem,
                                   client_key_len + 1u,
                                   NULL,
                                   0u,
                                   mbedtls_ctr_drbg_random,
                                   &conn->ctr_drbg);
        if (ret != 0) {
            BW_HTTP_LOGE("client key parse failed ret=%d", ret);
            return BW_HTTP_ERR_TLS_CERT;
        }
        conn->client_key_ready = 1u;

        ret = mbedtls_ssl_conf_own_cert(&conn->ssl_conf, &conn->client_crt, &conn->client_key);
        if (ret != 0) {
            BW_HTTP_LOGE("own cert config failed ret=%d", ret);
            return BW_HTTP_ERR_TLS_CERT;
        }
    }

    mbedtls_ssl_conf_rng(&conn->ssl_conf, mbedtls_ctr_drbg_random, &conn->ctr_drbg);

    ret = mbedtls_ssl_setup(&conn->ssl, &conn->ssl_conf);
    if (ret != 0) {
        BW_HTTP_LOGE("ssl_setup failed ret=%d", ret);
        return BW_HTTP_ERR_TLS;
    }

    ret = mbedtls_ssl_set_hostname(&conn->ssl, url->host);
    if (ret != 0) {
        BW_HTTP_LOGE("set_hostname failed ret=%d", ret);
        return BW_HTTP_ERR_TLS;
    }

    mbedtls_ssl_set_bio(&conn->ssl, &conn->fd, bw_http_socket_send, bw_http_socket_recv, NULL);
    conn->ssl_ready = 1u;
    return BW_HTTP_OK;
}

static void bw_http_conn_cleanup(bw_http_conn_t *conn)
{
    if (conn == NULL) {
        return;
    }
    if (conn->ssl_ready != 0u) {
        mbedtls_ssl_free(&conn->ssl);
        conn->ssl_ready = 0u;
    }
    if (conn->client_key_ready != 0u) {
        mbedtls_pk_free(&conn->client_key);
        conn->client_key_ready = 0u;
    }
    if (conn->client_crt_ready != 0u) {
        mbedtls_x509_crt_free(&conn->client_crt);
        conn->client_crt_ready = 0u;
    }
    if (conn->ca_ready != 0u) {
        mbedtls_x509_crt_free(&conn->ca);
        conn->ca_ready = 0u;
    }
    mbedtls_ssl_config_free(&conn->ssl_conf);
    mbedtls_ctr_drbg_free(&conn->ctr_drbg);
    mbedtls_entropy_free(&conn->entropy);
    if (conn->fd >= 0) {
        lwip_close(conn->fd);
        conn->fd = -1;
    }
}

static int bw_http_conn_send(bw_http_conn_t *conn, const uint8_t *data, size_t len)
{
    size_t sent = 0u;
    int n;

    while (sent < len) {
        if (conn->cancelled != NULL) {
            int rc = bw_http_wait_socket(conn, conn->fd, 1);
            if (rc < 0) return rc;
        }
        if (conn->https != 0) {
            n = mbedtls_ssl_write(&conn->ssl, data + sent, len - sent);
        } else {
            n = lwip_send(conn->fd, data + sent, len - sent, 0);
        }
        if (n > 0) {
            sent += (size_t)n;
            continue;
        }
        if ((conn->https != 0) && ((n == MBEDTLS_ERR_SSL_WANT_READ) || (n == MBEDTLS_ERR_SSL_WANT_WRITE))) {
            continue;
        }
        if (conn->cancelled != NULL && n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (conn->https != 0) {
            BW_HTTP_LOGE("tls send failed ret=%d sent=%lu len=%lu", n, (unsigned long)sent, (unsigned long)len);
        } else {
            BW_HTTP_LOGE("send failed fd=%d ret=%d errno=%d sent=%lu len=%lu",
                         conn->fd,
                         n,
                         errno,
                         (unsigned long)sent,
                         (unsigned long)len);
        }
        return BW_HTTP_ERR_SEND;
    }
    return BW_HTTP_OK;
}

static int bw_http_conn_recv(bw_http_conn_t *conn, uint8_t *buf, size_t len)
{
    int n;

    if (conn->https != 0) {
        for (;;) {
            n = mbedtls_ssl_read(&conn->ssl, buf, len);
            if (n > 0) {
                return n;
            }
            if ((n == MBEDTLS_ERR_SSL_WANT_READ) || (n == MBEDTLS_ERR_SSL_WANT_WRITE)) {
                continue;
            }
            if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
                return 0;
            }
            BW_HTTP_LOGE("tls recv failed ret=%d len=%lu", n, (unsigned long)len);
            return BW_HTTP_ERR_RECV;
        }
    }

    do {
        if (conn->cancelled != NULL) {
            int rc = bw_http_wait_socket(conn, conn->fd, 0);
            if (rc < 0) return rc;
        }
        n = lwip_recv(conn->fd, buf, len, 0);
    } while (conn->cancelled != NULL && n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
    if (n > 0) {
        return n;
    }
    if (n == 0) {
        BW_HTTP_LOGL("recv eof fd=%d", conn->fd);
        return 0;
    }
    if ((errno == EAGAIN) || (errno == EWOULDBLOCK)) {
        BW_HTTP_LOGE("recv timeout fd=%d len=%lu errno=%d", conn->fd, (unsigned long)len, errno);
        return BW_HTTP_ERR_RECV;
    }
    BW_HTTP_LOGE("recv failed fd=%d len=%lu errno=%d", conn->fd, (unsigned long)len, errno);
    return BW_HTTP_ERR_RECV;
}

static int bw_http_send_request(bw_http_conn_t *conn,
                                const bw_http_url_t *url,
                                const bw_http_options_t *opt,
                                const char *method,
                                const uint8_t *body,
                                size_t body_len)
{
    char *header;
    size_t used = 0u;
    char len_text[32];
    int rc = BW_HTTP_OK;

    header = (char *)pvPortMalloc(BW_HTTP_HEADER_MAX);
    if (header == NULL) {
        return BW_HTTP_ERR_NO_MEM;
    }
    header[0] = '\0';

    (void)snprintf(len_text, sizeof(len_text), "%lu", (unsigned long)body_len);

    if (bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, method) != BW_HTTP_OK ||
        bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, " ") != BW_HTTP_OK ||
        bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, url->path) != BW_HTTP_OK ||
        bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, " HTTP/1.1\r\nHost: ") != BW_HTTP_OK ||
        bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, url->host) != BW_HTTP_OK) {
        rc = BW_HTTP_ERR_OVERFLOW;
        goto out;
    }

    if (((url->port != 80u) && (strcmp(url->scheme, "http") == 0)) ||
        ((url->port != 443u) && (strcmp(url->scheme, "https") == 0))) {
        char port_text[16];
        (void)snprintf(port_text, sizeof(port_text), ":%u", (unsigned)url->port);
        if (bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, port_text) != BW_HTTP_OK) {
            rc = BW_HTTP_ERR_OVERFLOW;
            goto out;
        }
    }

    if (bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "\r\nUser-Agent: ") != BW_HTTP_OK ||
        bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used,
                           (opt->user_agent != NULL) ? opt->user_agent : BW_HTTP_DEFAULT_USER_AGENT) != BW_HTTP_OK ||
        bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "\r\nAccept: */*\r\nConnection: close\r\n") != BW_HTTP_OK) {
        rc = BW_HTTP_ERR_OVERFLOW;
        goto out;
    }

    if (strcmp(method, "POST") == 0) {
        if (bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "Content-Length: ") != BW_HTTP_OK ||
            bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, len_text) != BW_HTTP_OK ||
            bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "\r\n") != BW_HTTP_OK) {
            rc = BW_HTTP_ERR_OVERFLOW;
            goto out;
        }
        if (body_len > 0u) {
            if (bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "Content-Type: ") != BW_HTTP_OK ||
                bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used,
                                    (opt->content_type != NULL) ? opt->content_type : "application/octet-stream") != BW_HTTP_OK ||
                bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "\r\n") != BW_HTTP_OK) {
                rc = BW_HTTP_ERR_OVERFLOW;
                goto out;
            }
        }
    }

    if (bw_http_append_str(header, BW_HTTP_HEADER_MAX, &used, "\r\n") != BW_HTTP_OK) {
        rc = BW_HTTP_ERR_OVERFLOW;
        goto out;
    }

    BW_HTTP_LOGL("%s %s://%s:%u%s", method, url->scheme, url->host, (unsigned)url->port, url->path);
    BW_HTTP_LOGL("request host=%s:%u header_bytes=%lu body_bytes=%lu",
                 url->host,
                 (unsigned)url->port,
                 (unsigned long)used,
                 (unsigned long)body_len);
    BW_HTTP_LOGD("request header:\n%s", header);

    rc = bw_http_conn_send(conn, (const uint8_t *)header, used);
    if (rc != BW_HTTP_OK) goto out;
    if ((body != NULL) && (body_len > 0u)) {
        rc = bw_http_conn_send(conn, body, body_len);
        if (rc != BW_HTTP_OK) goto out;
    }
    BW_HTTP_LOGL("request sent header_bytes=%lu body_bytes=%lu", (unsigned long)used, (unsigned long)body_len);

out:
    vPortFree(header);
    return rc;
}

static int bw_http_transfer_response(bw_http_conn_t *conn,
                                     const bw_http_url_t *url,
                                     const bw_http_options_t *opt,
                                     bw_http_body_cb_t body_cb,
                                     void *body_user,
                                     bw_http_response_t *resp)
{
    bw_http_rx_ctx_t *rx_ctx;
    uint8_t *rx;
    char *header;
    size_t header_used = 0u;
    size_t header_before = 0u;
    size_t consumed_from_rx;
    int n;
    int header_done = 0;
    int status_code = 0;
    uint32_t content_length = 0u;
    uint8_t has_content_length = 0u;
    uint8_t chunked = 0u;
    uint32_t total = 0u;

    (void)url;

    rx_ctx = (bw_http_rx_ctx_t *)pvPortMalloc(sizeof(*rx_ctx));
    if (rx_ctx == NULL) {
        return BW_HTTP_ERR_NO_MEM;
    }
    rx = rx_ctx->rx;
    header = rx_ctx->header;
    header[0] = '\0';

    BW_HTTP_LOGL("recv start fd=%d", conn->fd);
    while ((n = bw_http_conn_recv(conn, rx, BW_HTTP_RX_MAX)) > 0) {
        size_t body_len;
        uint8_t *body;

        if (header_done == 0) {
            BW_HTTP_LOGL("recv first bytes=%d", n);
        }
        body = rx;
        body_len = (size_t)n;

        if (header_done == 0) {
            size_t copy_len;
            char *hdr_end;

            header_before = header_used;
            if (header_used < (BW_HTTP_HEADER_MAX - 1u)) {
                copy_len = (BW_HTTP_HEADER_MAX - 1u) - header_used;
                if (copy_len > body_len) {
                    copy_len = body_len;
                }
                memcpy(header + header_used, body, copy_len);
                header_used += copy_len;
                header[header_used] = '\0';
            } else {
                copy_len = 0u;
            }

            hdr_end = strstr(header, "\r\n\r\n");
            if (hdr_end == NULL) {
                if (copy_len < body_len) {
                    BW_HTTP_LOGE("response header overflow");
                    vPortFree(rx_ctx);
                    return BW_HTTP_ERR_OVERFLOW;
                }
                continue;
            }

            if (bw_http_read_status_line(header, &status_code) != BW_HTTP_OK) {
                BW_HTTP_LOGE("bad status line");
                vPortFree(rx_ctx);
                return BW_HTTP_ERR_HTTP_STATUS;
            }

            if (bw_http_header_is_chunked(header) != 0) {
                BW_HTTP_LOGW("chunked transfer unsupported");
                vPortFree(rx_ctx);
                return BW_HTTP_ERR_UNSUPPORTED;
            }
            chunked = 0u;
            if (bw_http_header_content_length(header, &content_length) == BW_HTTP_OK) {
                has_content_length = 1u;
            }

            if (resp != NULL) {
                resp->status_code = status_code;
                resp->content_length = content_length;
                resp->body_bytes = 0u;
                resp->chunked = chunked;
                resp->https = (uint8_t)conn->https;
            }

            BW_HTTP_LOGL("status=%d content_length=%lu", status_code, (unsigned long)content_length);
            BW_HTTP_LOGD("response header:\n%s", header);

            if (((status_code < 200) || (status_code >= 300)) &&
                ((opt == NULL) || (opt->deliver_body_on_error_status == 0u))) {
                vPortFree(rx_ctx);
                return BW_HTTP_ERR_HTTP_STATUS;
            }

            consumed_from_rx = (size_t)(hdr_end - header + 4) - header_before;
            if (consumed_from_rx > body_len) {
                consumed_from_rx = body_len;
            }
            body = rx + consumed_from_rx;
            body_len = body_len - consumed_from_rx;
            header_done = 1;
        }

        if (body_len == 0u) {
            continue;
        }

        if (has_content_length != 0u) {
            uint32_t remain;

            if (total >= content_length) {
                break;
            }
            remain = content_length - total;
            if (body_len > (size_t)remain) {
                body_len = (size_t)remain;
            }
        }

        if (body_cb != NULL) {
            if (body_cb(body, (uint32_t)body_len, body_user) != 0) {
                BW_HTTP_LOGW("aborted by callback");
                vPortFree(rx_ctx);
                return BW_HTTP_ERR_ABORTED;
            }
        }

        if ((UINT32_MAX - total) < (uint32_t)body_len) {
            vPortFree(rx_ctx);
            return BW_HTTP_ERR_OVERFLOW;
        }
        total += (uint32_t)body_len;

        if ((has_content_length != 0u) && (total >= content_length)) {
            break;
        }
    }

    if (n < 0) {
        BW_HTTP_LOGE("transfer failed header_done=%d header_used=%lu body_bytes=%lu",
                     header_done,
                     (unsigned long)header_used,
                     (unsigned long)total);
        vPortFree(rx_ctx);
        return n;
    }
    if (header_done == 0) {
        BW_HTTP_LOGE("response missing header header_used=%lu", (unsigned long)header_used);
        vPortFree(rx_ctx);
        return BW_HTTP_ERR_HTTP_STATUS;
    }
    if ((has_content_length != 0u) && (total != content_length)) {
        BW_HTTP_LOGW("body truncated total=%lu expected=%lu",
                     (unsigned long)total,
                     (unsigned long)content_length);
        vPortFree(rx_ctx);
        return BW_HTTP_ERR_RECV;
    }

    if (resp != NULL) {
        resp->status_code = status_code;
        resp->content_length = content_length;
        resp->body_bytes = total;
        resp->chunked = chunked;
        resp->https = (uint8_t)conn->https;
    }
    vPortFree(rx_ctx);
    return ((status_code >= 200) && (status_code < 300)) ? BW_HTTP_OK : BW_HTTP_ERR_HTTP_STATUS;
}

static int bw_http_request_internal(const char *method,
                                    const char *url_text,
                                    const bw_http_options_t *opt_in,
                                    const uint8_t *body,
                                    size_t body_len,
                                    bw_http_body_cb_t body_cb,
                                    void *body_user,
                                    bw_http_response_t *resp, int (*cancelled)(void))
{
    bw_http_url_t url;
    bw_http_conn_t *conn;
    const bw_http_options_t *opt;
    int rc;

    if ((method == NULL) || (url_text == NULL)) {
        return BW_HTTP_ERR_PARAM;
    }

    opt = bw_http_effective_opt(opt_in);
    if ((opt->timeout_ms == 0u) || (opt->timeout_ms > 30000u)) {
        return BW_HTTP_ERR_PARAM;
    }

    conn = (bw_http_conn_t *)pvPortMalloc(sizeof(*conn));
    if (conn == NULL) {
        return BW_HTTP_ERR_NO_MEM;
    }
    memset(conn, 0, sizeof(*conn));
    conn->fd = -1;
    conn->opt = opt;
    conn->cancelled = cancelled;
    if (cancelled != NULL) conn->started_ms = sys_now();

    rc = bw_http_parse_url(url_text, &url);
    if (rc != BW_HTTP_OK) {
        BW_HTTP_LOGE("bad url: %s", url_text);
        vPortFree(conn);
        return rc;
    }

    conn->https = (uint8_t)(strcmp(url.scheme, "https") == 0);
    if ((conn->https == 0u) && (strcmp(url.scheme, "http") != 0)) {
        vPortFree(conn);
        return BW_HTTP_ERR_URL;
    }

    if ((conn->https != 0u) && (opt->verify_peer != 0u) &&
        (bw_http_select_ca_der(opt) == NULL)) {
        vPortFree(conn);
        return BW_HTTP_ERR_TLS_CERT;
    }

    if (cancelled != NULL && conn->https) {
        vPortFree(conn);
        return BW_HTTP_ERR_UNSUPPORTED;
    }
    conn->fd = cancelled ? bw_http_connect_interruptible(conn, &url) :
                           bw_http_connect_socket(&url, (int)opt->timeout_ms);
    if (conn->fd < 0) {
        rc = conn->fd;
        vPortFree(conn);
        return rc;
    }

    if (conn->https != 0u) {
        rc = bw_http_tls_setup(conn, &url, opt);
        if (rc != BW_HTTP_OK) {
            bw_http_conn_cleanup(conn);
            vPortFree(conn);
            return rc;
        }
        rc = mbedtls_ssl_handshake(&conn->ssl);
        while ((rc == MBEDTLS_ERR_SSL_WANT_READ) || (rc == MBEDTLS_ERR_SSL_WANT_WRITE)) {
            rc = mbedtls_ssl_handshake(&conn->ssl);
        }
        if (rc != 0) {
            BW_HTTP_LOGE("tls handshake failed ret=%d", rc);
            bw_http_conn_cleanup(conn);
            vPortFree(conn);
            return BW_HTTP_ERR_TLS;
        }
        if ((opt->verify_peer != 0u) && (mbedtls_ssl_get_verify_result(&conn->ssl) != 0u)) {
            BW_HTTP_LOGE("tls verify failed");
            bw_http_conn_cleanup(conn);
            vPortFree(conn);
            return BW_HTTP_ERR_TLS_CERT;
        }
        BW_HTTP_LOGL("tls ok host=%s version=%s cipher=%s",
                     url.host,
                     mbedtls_ssl_get_version(&conn->ssl),
                     mbedtls_ssl_get_ciphersuite(&conn->ssl));
    }

    rc = bw_http_send_request(conn, &url, opt, method, body, body_len);
    if (rc != BW_HTTP_OK) {
        bw_http_conn_cleanup(conn);
        vPortFree(conn);
        return rc;
    }

    rc = bw_http_transfer_response(conn, &url, opt, body_cb, body_user, resp);
    if (rc == BW_HTTP_OK && cancelled != NULL) rc = bw_http_check_request(conn, NULL);
    if (rc != BW_HTTP_OK) {
        bw_http_conn_cleanup(conn);
        vPortFree(conn);
        return rc;
    }

    bw_http_conn_cleanup(conn);
    vPortFree(conn);
    return BW_HTTP_OK;
}

int bw_http_get(const char *url,
                const bw_http_options_t *opt,
                bw_http_body_cb_t body_cb,
                void *body_user,
                bw_http_response_t *resp)
{
    return bw_http_request_internal("GET", url, opt, NULL, 0u, body_cb, body_user, resp, NULL);
}

int bw_http_post(const char *url,
                 const bw_http_options_t *opt,
                 const uint8_t *body,
                 size_t body_len,
                 bw_http_body_cb_t body_cb,
                 void *body_user,
                 bw_http_response_t *resp)
{
    if ((body == NULL) && (body_len != 0u)) {
        return BW_HTTP_ERR_PARAM;
    }
    return bw_http_request_internal("POST", url, opt, body, body_len, body_cb, body_user, resp, NULL);
}

int bw_http_post_interruptible(const char *url, const bw_http_options_t *opt,
                               const uint8_t *body, size_t body_len,
                               bw_http_body_cb_t body_cb, void *user, bw_http_response_t *resp,
                               int (*cancelled)(void))
{
    if (cancelled == NULL || (body == NULL && body_len != 0u)) return BW_HTTP_ERR_PARAM;
    return bw_http_request_internal("POST", url, opt, body, body_len, body_cb, user, resp, cancelled);
}

const char *bw_http_errstr(int rc)
{
    switch (rc) {
        case BW_HTTP_OK: return "ok";
        case BW_HTTP_ERR_PARAM: return "bad parameter";
        case BW_HTTP_ERR_URL: return "invalid url";
        case BW_HTTP_ERR_RESOLVE: return "dns resolve failed";
        case BW_HTTP_ERR_SOCKET: return "socket failed";
        case BW_HTTP_ERR_CONNECT: return "connect failed";
        case BW_HTTP_ERR_TLS: return "tls failed";
        case BW_HTTP_ERR_TLS_CERT: return "tls certificate failed";
        case BW_HTTP_ERR_SEND: return "send failed";
        case BW_HTTP_ERR_RECV: return "recv failed";
        case BW_HTTP_ERR_HTTP_STATUS: return "http status not 2xx";
        case BW_HTTP_ERR_ABORTED: return "aborted";
        case BW_HTTP_ERR_UNSUPPORTED: return "unsupported feature";
        case BW_HTTP_ERR_OVERFLOW: return "buffer overflow";
        case BW_HTTP_ERR_NO_MEM: return "out of memory";
        case BW_HTTP_ERR_TIMEOUT: return "request timed out";
        default: return "unknown";
    }
}
