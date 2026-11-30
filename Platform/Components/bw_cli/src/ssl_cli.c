#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_CLI.h"

#include "bsp_uart.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lwip/ip4_addr.h"
#include "lwip/sockets.h"

#if defined(U560_MBEDTLS_TLS_CLIENT_ENABLE) && (U560_MBEDTLS_TLS_CLIENT_ENABLE == 1)
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/ssl.h"
#endif

#define SSL_CLI_STACK_DEPTH        (configMINIMAL_STACK_SIZE * 10u)
#define SSL_CLI_TASK_PRIORITY      3u
#define SSL_CLI_IP_MAX_LEN         40u
#define SSL_CLI_SNI_MAX_LEN        96u
#define SSL_CLI_TIMEOUT_MS         10000

typedef struct
{
    char ip[SSL_CLI_IP_MAX_LEN];
    char sni[SSL_CLI_SNI_MAX_LEN];
    uint16_t port;
} ssl_cli_job_t;

static volatile BaseType_t g_ssl_cli_busy = pdFALSE;

static void ssl_cli_emit(const char *text)
{
    if (text != NULL) {
        bsp_uart_write(text, (int)strlen(text));
    }
}

static BaseType_t ssl_cli_get_param_string(const char *command,
                                           BaseType_t index,
                                           char *buffer,
                                           size_t buffer_len)
{
    const char *param;
    BaseType_t param_len;

    param = FreeRTOS_CLIGetParameter(command, index, &param_len);
    if ((param == NULL) || (buffer == NULL) || (buffer_len == 0u)) {
        return pdFALSE;
    }

    if ((size_t)param_len >= buffer_len) {
        param_len = (BaseType_t)(buffer_len - 1u);
    }

    memcpy(buffer, param, (size_t)param_len);
    buffer[param_len] = '\0';
    return pdTRUE;
}

static BaseType_t ssl_cli_param_eq(const char *param, BaseType_t len, const char *expected)
{
    size_t expected_len;

    if ((param == NULL) || (expected == NULL) || (len <= 0)) {
        return pdFALSE;
    }

    expected_len = strlen(expected);
    return ((size_t)len == expected_len) && (strncmp(param, expected, expected_len) == 0);
}

static uint16_t ssl_cli_parse_port(const char *text, uint16_t default_port)
{
    unsigned long port;

    if ((text == NULL) || (text[0] == '\0')) {
        return default_port;
    }

    port = strtoul(text, NULL, 10);
    if ((port == 0ul) || (port > 65535ul)) {
        return default_port;
    }

    return (uint16_t)port;
}

#if defined(U560_MBEDTLS_TLS_CLIENT_ENABLE) && (U560_MBEDTLS_TLS_CLIENT_ENABLE == 1)

static void ssl_cli_format_ret(const char *label, int ret, char *buffer, size_t buffer_len)
{
    char errbuf[128];

    errbuf[0] = '\0';
    mbedtls_strerror(ret, errbuf, sizeof(errbuf));
    (void)snprintf(buffer,
                   buffer_len,
                   "%s failed: ret=%d (0x%04x) %s\r\n",
                   label,
                   ret,
                   (unsigned)(ret < 0 ? (unsigned)(-ret) : (unsigned)ret),
                   errbuf);
}

static int ssl_cli_socket_send(void *ctx, const unsigned char *buf, size_t len)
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

static int ssl_cli_socket_recv(void *ctx, unsigned char *buf, size_t len)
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
        return MBEDTLS_ERR_SSL_WANT_READ;
    }

    return -1;
}

static void ssl_cli_task(void *pvParameters)
{
    ssl_cli_job_t *job = (ssl_cli_job_t *)pvParameters;
    struct sockaddr_in server_addr;
    ip4_addr_t ip4;
    int fd = -1;
    int ret = 0;
    int timeout_ms = SSL_CLI_TIMEOUT_MS;
    char line[256];
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    mbedtls_ssl_config conf;
    mbedtls_ssl_context ssl;
    const char *pers = "u560_ssl_cli";

    portTASK_USES_FLOATING_POINT();

    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&ctr_drbg);
    mbedtls_ssl_config_init(&conf);
    mbedtls_ssl_init(&ssl);

    ssl_cli_emit("ssl: start TLS probe\r\n");

    if (!ip4addr_aton(job->ip, &ip4)) {
        ssl_cli_emit("ssl: invalid IPv4 address\r\n");
        goto cleanup;
    }

    fd = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        (void)snprintf(line, sizeof(line), "ssl: socket() failed errno=%d\r\n", errno);
        ssl_cli_emit(line);
        goto cleanup;
    }

    (void)lwip_setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout_ms, sizeof(timeout_ms));
    (void)lwip_setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout_ms, sizeof(timeout_ms));

    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = lwip_htons(job->port);
    server_addr.sin_addr.s_addr = ip4.addr;

    (void)snprintf(line,
                   sizeof(line),
                   "ssl: tcp connect %s:%u sni=%s\r\n",
                   job->ip,
                   (unsigned)job->port,
                   job->sni[0] != '\0' ? job->sni : "(none)");
    ssl_cli_emit(line);

    if (lwip_connect(fd, (const struct sockaddr *)&server_addr, sizeof(server_addr)) != 0) {
        (void)snprintf(line, sizeof(line), "ssl: connect() failed errno=%d\r\n", errno);
        ssl_cli_emit(line);
        goto cleanup;
    }

    ret = mbedtls_ctr_drbg_seed(&ctr_drbg,
                                mbedtls_entropy_func,
                                &entropy,
                                (const unsigned char *)pers,
                                strlen(pers));
    if (ret != 0) {
        ssl_cli_format_ret("ssl: ctr_drbg_seed", ret, line, sizeof(line));
        ssl_cli_emit(line);
        goto cleanup;
    }

    ret = mbedtls_ssl_config_defaults(&conf,
                                      MBEDTLS_SSL_IS_CLIENT,
                                      MBEDTLS_SSL_TRANSPORT_STREAM,
                                      MBEDTLS_SSL_PRESET_DEFAULT);
    if (ret != 0) {
        ssl_cli_format_ret("ssl: config_defaults", ret, line, sizeof(line));
        ssl_cli_emit(line);
        goto cleanup;
    }

    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &ctr_drbg);

    ret = mbedtls_ssl_setup(&ssl, &conf);
    if (ret != 0) {
        ssl_cli_format_ret("ssl: ssl_setup", ret, line, sizeof(line));
        ssl_cli_emit(line);
        goto cleanup;
    }

    if (job->sni[0] != '\0') {
        ret = mbedtls_ssl_set_hostname(&ssl, job->sni);
        if (ret != 0) {
            ssl_cli_format_ret("ssl: set_hostname", ret, line, sizeof(line));
            ssl_cli_emit(line);
            goto cleanup;
        }
    }

    mbedtls_ssl_set_bio(&ssl, &fd, ssl_cli_socket_send, ssl_cli_socket_recv, NULL);

    for (;;) {
        ret = mbedtls_ssl_handshake(&ssl);
        if (ret == 0) {
            break;
        }
        if ((ret == MBEDTLS_ERR_SSL_WANT_READ) ||
            (ret == MBEDTLS_ERR_SSL_WANT_WRITE)) {
            continue;
        }

        ssl_cli_format_ret("ssl: handshake", ret, line, sizeof(line));
        ssl_cli_emit(line);
        goto cleanup;
    }

    (void)snprintf(line,
                   sizeof(line),
                   "ssl: handshake OK version=%s cipher=%s verify=0x%08lx\r\n",
                   mbedtls_ssl_get_version(&ssl),
                   mbedtls_ssl_get_ciphersuite(&ssl),
                   (unsigned long)mbedtls_ssl_get_verify_result(&ssl));
    ssl_cli_emit(line);

    ret = mbedtls_ssl_close_notify(&ssl);
    if ((ret != 0) &&
        (ret != MBEDTLS_ERR_SSL_WANT_READ) &&
        (ret != MBEDTLS_ERR_SSL_WANT_WRITE)) {
        ssl_cli_format_ret("ssl: close_notify", ret, line, sizeof(line));
        ssl_cli_emit(line);
    } else {
        ssl_cli_emit("ssl: session closed\r\n");
    }

cleanup:
    if (fd >= 0) {
        (void)lwip_close(fd);
    }

    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_ctr_drbg_free(&ctr_drbg);
    mbedtls_entropy_free(&entropy);

    g_ssl_cli_busy = pdFALSE;
    vPortFree(job);
    vTaskDelete(NULL);
}

#endif /* U560_MBEDTLS_TLS_CLIENT_ENABLE == 1 */

static BaseType_t prvSslCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *subcmd;
    BaseType_t subcmd_len;

    subcmd = FreeRTOS_CLIGetParameter(pcCommandString, 1, &subcmd_len);
    if (subcmd == NULL) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: ssl info | ssl connect <ipv4> [port] [sni]\r\n");
        return pdFALSE;
    }

    if (ssl_cli_param_eq(subcmd, subcmd_len, "info")) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
#if defined(U560_MBEDTLS_PROFILE_FULL) && (U560_MBEDTLS_PROFILE_FULL == 1)
                       "ssl: profile=full tls_client=enabled auth=VERIFY_NONE entropy=lab-only\r\n"
#elif defined(U560_MBEDTLS_TLS_CLIENT_ENABLE) && (U560_MBEDTLS_TLS_CLIENT_ENABLE == 1)
                       "ssl: profile=min tls_client=enabled auth=VERIFY_NONE entropy=lab-only\r\n"
#else
                       "ssl: tls_client=disabled\r\n"
#endif
        );
        return pdFALSE;
    }

    if (!ssl_cli_param_eq(subcmd, subcmd_len, "connect")) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: ssl info | ssl connect <ipv4> [port] [sni]\r\n");
        return pdFALSE;
    }

#if !defined(U560_MBEDTLS_TLS_CLIENT_ENABLE) || (U560_MBEDTLS_TLS_CLIENT_ENABLE != 1)
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "ssl: TLS client path not built\r\n");
    return pdFALSE;
#else
    {
        ssl_cli_job_t *job;
        char port_text[16];

        if (g_ssl_cli_busy != pdFALSE) {
            (void)snprintf(pcWriteBuffer, xWriteBufferLen, "ssl: probe already running\r\n");
            return pdFALSE;
        }

        job = (ssl_cli_job_t *)pvPortMalloc(sizeof(*job));
        if (job == NULL) {
            (void)snprintf(pcWriteBuffer, xWriteBufferLen, "ssl: no memory for probe job\r\n");
            return pdFALSE;
        }

        memset(job, 0, sizeof(*job));

        if (ssl_cli_get_param_string(pcCommandString, 2, job->ip, sizeof(job->ip)) == pdFALSE) {
            vPortFree(job);
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "usage: ssl connect <ipv4> [port] [sni]\r\n");
            return pdFALSE;
        }

        if (ssl_cli_get_param_string(pcCommandString, 3, port_text, sizeof(port_text)) == pdTRUE) {
            job->port = ssl_cli_parse_port(port_text, 443u);
        } else {
            job->port = 443u;
        }

        (void)ssl_cli_get_param_string(pcCommandString, 4, job->sni, sizeof(job->sni));

        g_ssl_cli_busy = pdTRUE;
        if (xTaskCreate(ssl_cli_task,
                        "sslcli",
                        SSL_CLI_STACK_DEPTH,
                        job,
                        SSL_CLI_TASK_PRIORITY,
                        NULL) != pdPASS) {
            g_ssl_cli_busy = pdFALSE;
            vPortFree(job);
            (void)snprintf(pcWriteBuffer, xWriteBufferLen, "ssl: failed to create probe task\r\n");
            return pdFALSE;
        }

        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "ssl: probe started, target=%s:%u sni=%s\r\n",
                       job->ip,
                       (unsigned)job->port,
                       job->sni[0] != '\0' ? job->sni : "(none)");
        return pdFALSE;
    }
#endif
}

static const CLI_Command_Definition_t xSslCommand =
{
    "ssl",
    "ssl info\r\nssl connect <ipv4> [port] [sni]\r\n",
    prvSslCommand,
    -1
};

void ssl_cli_register(void)
{
    (void)FreeRTOS_CLIRegisterCommand(&xSslCommand);
}
