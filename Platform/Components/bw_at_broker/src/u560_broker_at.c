/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_broker_at.c
Description : Modem AT request serialization and response dispatch.
History:
***************************************************************************/

#include "u560_at_broker.h"
#include "u560_vserial.h"
#include "basic_io.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* AT line id used by this broker (kept local so the broker no longer depends
 * on the cellular manager internal header). */
#define U560_BROKER_AT_LINE_ID 0

/* AT broker log levels (independent of the cellular manager log config). */
#include "u560_mod.h"
#define U560_BROKER_AT_LOG_ERROR(...) u560_log_printf(U560_LOG_AT, U560_LOG_ERROR, __VA_ARGS__)
#define U560_BROKER_AT_LOG_WARN(...) u560_log_printf(U560_LOG_AT, U560_LOG_WARN, __VA_ARGS__)
#define U560_BROKER_AT_LOG_IMPORTANT(...) u560_log_printf(U560_LOG_AT, U560_LOG_INFO, __VA_ARGS__)
#define U560_BROKER_AT_LOG_INFO(...) u560_log_printf(U560_LOG_AT, U560_LOG_DEBUG, __VA_ARGS__)
#define U560_BROKER_AT_LOG_DEBUG(...) u560_log_printf(U560_LOG_AT, U560_LOG_VERBOSE, __VA_ARGS__)

/* Modem availability: 0 = unknown, 1 = ready, 2 = unavailable (CP crashed). */
static uint8_t s_modem_available = 0u;

void u560_at_broker_set_modem_available(uint8_t available)
{
    s_modem_available = available;
}

uint8_t u560_at_broker_get_modem_available(void)
{
    return s_modem_available;
}

// Windows 兼容的 ntohs 实现
static inline uint16_t ntohs(uint16_t netshort)
{
    return (netshort >> 8) | (netshort << 8);
}

#define U560_BROKER_AT_TASK_NAME            "cell_at"
#define U560_BROKER_AT_TASK_STACK           (configMINIMAL_STACK_SIZE * 4u)
#define U560_BROKER_AT_TASK_PRIORITY        (tskIDLE_PRIORITY + 4u)
#define U560_BROKER_AT_QUEUE_LENGTH         8u
#define U560_BROKER_AT_IDLE_WAIT_MS         100u
#define U560_BROKER_AT_RSP_SIZE             512
#define U560_BROKER_AT_HEAD_SIZE            32u
#define U560_BROKER_AT_MUX_HEAD_SIZE        8u
#define MUX_MAGIC_BYTE                        0x9f
/* Consecutive SERIAL errors before the TX ring is force-flushed; each error
 * costs one write timeout, so 6 x 5s ~= 30s of dead channel before recovery. */
#define U560_BROKER_AT_TX_FLUSH_STREAK      6u



typedef enum
{
    U560_BROKER_AT_OP_SEND_WAIT = 0,
    U560_BROKER_AT_OP_FLUSH_RX
} u560_broker_at_op_t;

typedef struct
{
    u560_broker_at_op_t op;
    int line_id;
    const char *cmd;
    uint32_t timeout_ms;
    uint32_t idle_ms;
    char *rxbuf;
    size_t rxbuf_size;
    size_t rx_used;
    char expected_head[U560_BROKER_AT_HEAD_SIZE];
    SemaphoreHandle_t done;
    int result;
} u560_broker_at_request_t;

typedef struct
{
    QueueHandle_t queue;
    SemaphoreHandle_t api_lock;
    TaskHandle_t task;
    int line_id;
    uint32_t initialized;
    volatile uint32_t stop_requested;
    union {
        MuxHeader header;
        uint8_t raw[U560_BROKER_AT_MUX_HEAD_SIZE];
    } at_rsp_head;

    uint16_t usrecv_at_len;  // MUX数据长度
    uint8_t uclink_id;    // MUX链路ID

    uint8_t at_rsp_head_idx ;
    char response_buf[U560_BROKER_AT_RSP_SIZE];
    int response_len ;
    char urc_buf[U560_BROKER_AT_RSP_SIZE];
    int urc_len ;

    u560_at_broker_urc_handler_t urc_handler;
    void *urc_handler_arg;
} u560_broker_at_context_t;

static u560_broker_at_context_t s_at_ctx={0};
static uint32_t s_tx_error_streak;

static size_t prvBuildAtFrame(char *out, size_t capacity, const char *cmd)
{
    if (out == NULL || cmd == NULL || *cmd == '\0')
    {
        return 0U;
    }
    size_t length = strlen(cmd);
    char last = cmd[length - 1U];
    const char *ending = "\r\n";
    if (last == '\r')
    {
        ending = "\n";
    }
    else if (last == '\n')
    {
        ending = "";
    }
    size_t extra = strlen(ending);
    if (length >= capacity || extra >= capacity - length)
    {
        return 0U;
    }
    memcpy(out, cmd, length);
    memcpy(out + length, ending, extra + 1U);
    return length + extra;
}

static uint32_t prvElapsedMs(TickType_t start_tick)
{
    return (uint32_t)((xTaskGetTickCount() - start_tick) * portTICK_PERIOD_MS);
}

static const char *prvTrimLine(char *line)
{
    char *start = line;
    char *end;

    if (line == (char *)0)
    {
        return "";
    }

    while ((*start != '\0') && isspace((unsigned char)*start))
    {
        start++;
    }

    end = start + strlen(start);
    while ((end > start) && isspace((unsigned char)end[-1]))
    {
        end--;
    }

    *end = '\0';
    return start;
}

static int prvLineIsFinal(const char *line)
{
    if (strstr(line, "OK")) return 1;
    if (strstr(line, "ERROR")) return 1;
    if (strstr(line, "CONNECT") ) return 1;
    if (strstr(line, "+CME ERROR") ) return 1;
    if (strstr(line, "+CMS ERROR") ) return 1;
    return 0;
}

static int prvLineHasHead(const char *line, const char *head)
{
    size_t head_len;

    if ((line == (const char *)0) || (head == (const char *)0) || (*head == '\0'))
    {
        return 0;
    }

    head_len = strlen(head);
    return strncmp(line, head, head_len) == 0;
}

static int prvInferExpectedHead(const char *cmd, char *out, size_t out_len)
{
    const char *p;
    const char *start;
    size_t len;

    if ((cmd == (const char *)0) || (out == (char *)0) || (out_len < 3u))
    {
        return -1;
    }

    out[0] = '\0';
    p = cmd;
    while ((*p != '\0') && isspace((unsigned char)*p))
    {
        p++;
    }

    if (((p[0] != 'A') && (p[0] != 'a')) || ((p[1] != 'T') && (p[1] != 't')))
    {
        return -1;
    }

    p += 2;
    while ((*p != '\0') && isspace((unsigned char)*p))
    {
        p++;
    }

    if ((*p != '+') && (*p != '^') && (*p != '#') && (*p != '%'))
    {
        return -1;
    }

    start = p;
    while ((*p != '\0') &&
           !isspace((unsigned char)*p) &&
           (*p != '?') &&
           (*p != '=') &&
           (*p != ';'))
    {
        p++;
    }

    len = (size_t)(p - start);
    if ((len == 0u) || (len + 2u > out_len))
    {
        return -1;
    }

    memcpy(out, start, len);
    out[len++] = ':';
    out[len] = '\0';
    return 0;
}

static int prvLineIsCommandEcho(const u560_broker_at_request_t *request, const char *line)
{
    char cmd_buf[96];
    size_t len;
    const char *trimmed_cmd;

    if ((request == (const u560_broker_at_request_t *)0) ||
        (request->cmd == (const char *)0) ||
        (line == (const char *)0))
    {
        return 0;
    }

    len = strlen(request->cmd);
    if (len >= sizeof(cmd_buf))
    {
        len = sizeof(cmd_buf) - 1u;
    }

    memcpy(cmd_buf, request->cmd, len);
    cmd_buf[len] = '\0';
    trimmed_cmd = prvTrimLine(cmd_buf);
    return strcmp(trimmed_cmd, line) == 0;
}

static u560_at_broker_result_t prvAppendResponseLine(u560_broker_at_request_t *request, const char *line)
{
    size_t line_len;
    size_t remaining;

    if ((request == (u560_broker_at_request_t *)0) ||
        (request->rxbuf == (char *)0) ||
        (request->rxbuf_size < 2u) ||
        (line == (const char *)0))
    {
        return U560_AT_BROKER_ERROR_INVALID_PARAM;
    }

    line_len = strlen(line);
    remaining = request->rxbuf_size - request->rx_used;

    if (request->rx_used != 0u)
    {
        if (remaining <= 2u)
        {
            return -4;
        }

        request->rxbuf[request->rx_used++] = '\r';
        request->rxbuf[request->rx_used++] = '\n';
        remaining = request->rxbuf_size - request->rx_used;
    }

    if ((line_len + 1u) > remaining)
    {
        return -4;
    }

    if (line_len != 0u)
    {
        memcpy(&request->rxbuf[request->rx_used], line, line_len);
        request->rx_used += line_len;
    }

    request->rxbuf[request->rx_used] = '\0';
    return U560_AT_BROKER_SUCCESS;
}
static void prvResetRspParser(u560_broker_at_context_t *ctx)
{
    if (ctx == (u560_broker_at_context_t *)0)
    {
        return;
    }

    ctx->response_len = 0;
    memset(ctx->response_buf, 0, U560_BROKER_AT_RSP_SIZE);
}
static void prvResetLineParser(u560_broker_at_context_t *ctx)
{
    if (ctx == (u560_broker_at_context_t *)0)
    {
        return;
    }

    ctx->response_len = 0;
    memset(ctx->response_buf, 0, U560_BROKER_AT_RSP_SIZE);
    ctx->urc_len = 0;
    memset(ctx->urc_buf, 0, U560_BROKER_AT_RSP_SIZE);
    ctx->usrecv_at_len = 0;
    ctx->uclink_id = 0;
    ctx->at_rsp_head_idx = 0;
    memset(&ctx->at_rsp_head, 0, sizeof(ctx->at_rsp_head));
}

static void prvDispatchUrcLine(u560_broker_at_context_t *ctx, const char *line)
{
    u560_at_broker_urc_handler_t handler;
    void *handler_arg;

    /* URC lines have no command owner; keep them routed through the cellular manager hook. */
    handler = ctx->urc_handler;
    handler_arg = ctx->urc_handler_arg;
    if (handler != (u560_at_broker_urc_handler_t)0)
    {
        handler(ctx->line_id, line, handler_arg);
    }
}



static void prvCompleteRequest(u560_broker_at_request_t **current, int result)
{
    u560_broker_at_request_t *request;

    if ((current == (u560_broker_at_request_t **)0) || (*current == (u560_broker_at_request_t *)0))
    {
        return;
    }

    request = *current;
    request->result = result;

    if (request->done != NULL)
    {
        (void)xSemaphoreGive(request->done);
    }

    *current = (u560_broker_at_request_t *)0;
}




static void prvProcess_mux_header(u560_broker_at_context_t *ctx, const uint8_t *data, size_t *idx, size_t data_len) {
    if(0==ctx->at_rsp_head_idx)
    {
        // 过滤回车、换行和空格
        while (*idx < data_len && (data[*idx] == '\r' || data[*idx] == '\n' || data[*idx] == ' ')) {
            (*idx)++;
        }
        // 如果已经到达数据末尾，直接返回
        if (*idx >= data_len) {
            return;
        }
        U560_BROKER_AT_LOG_DEBUG("Starting MUX header parsing at index %d, first byte: 0x%02x", *idx, (unsigned char)data[*idx]);
    }
    ctx->at_rsp_head.raw[ctx->at_rsp_head_idx] = data[*idx];
    ctx->at_rsp_head_idx++;
    
    if (ctx->at_rsp_head_idx == U560_BROKER_AT_MUX_HEAD_SIZE) {
        ctx->at_rsp_head_idx = 0;
        
        // 检查MUX魔术字节
        U560_BROKER_AT_LOG_DEBUG("MUX header received: magic=0x%02x,0x%02x,0x%02x,0x%02x, link_id=%d, data_len=%d", 
                ctx->at_rsp_head.header.magic[0], ctx->at_rsp_head.header.magic[1],
                ctx->at_rsp_head.header.magic[2], ctx->at_rsp_head.header.magic[3],
                ctx->at_rsp_head.header.link_id, ntohs(ctx->at_rsp_head.header.data_len));
                
        bool magic_valid = true;
        for (int i = 0; i < 4; i++) {
            if (ctx->at_rsp_head.header.magic[i] != MUX_MAGIC_BYTE) {
                magic_valid = false;
                break;
            }
        }
        
        if (!magic_valid) {
            U560_BROKER_AT_LOG_ERROR("Invalid MUX magic bytes: 0x%02x, 0x%02x, 0x%02x, 0x%02x", 
                    ctx->at_rsp_head.header.magic[0], ctx->at_rsp_head.header.magic[1],
                    ctx->at_rsp_head.header.magic[2], ctx->at_rsp_head.header.magic[3]);
            ctx->usrecv_at_len = 0;
            ctx->uclink_id = 0;
            return;
        }

        ctx->uclink_id = ctx->at_rsp_head.header.link_id;
        ctx->usrecv_at_len = ntohs(ctx->at_rsp_head.header.data_len);
        

        if (ctx->usrecv_at_len >= U560_BROKER_AT_RSP_SIZE) 
        {
            U560_BROKER_AT_LOG_ERROR("Data length overflow: %d", ctx->usrecv_at_len);
            ctx->usrecv_at_len = 0;
            ctx->uclink_id = 0;
            return;
        }
        
        U560_BROKER_AT_LOG_DEBUG("MUX header: link_id=%d, data_len=%d", ctx->uclink_id, ctx->usrecv_at_len);
    }
}

static void prvProcess_urc_data(u560_broker_at_context_t *ctx, const uint8_t *data, size_t idx) {
    if (ctx->urc_len < U560_BROKER_AT_RSP_SIZE - 1) 
    {
        ctx->urc_buf[ctx->urc_len] = data[idx];
        ctx->urc_len++;
        
        if (ctx->usrecv_at_len == 0) {
            ctx->urc_buf[ctx->urc_len] = '\0';
            U560_BROKER_AT_LOG_INFO("[URC] << %s, response_len=%d", ctx->urc_buf, ctx->urc_len);
            prvDispatchUrcLine(ctx, ctx->urc_buf);
            ctx->urc_len = 0;
            ctx->uclink_id = 0;
            // 只清零使用的部分，提高性能
            memset(ctx->urc_buf, 0, ctx->urc_len + 1);
        }
    } 
    else 
    {
        U560_BROKER_AT_LOG_ERROR("URC buffer overflow: %d bytes", ctx->urc_len);
        ctx->urc_len = 0;
        memset(ctx->urc_buf, 0, U560_BROKER_AT_RSP_SIZE);
        ctx->usrecv_at_len = 0;
        ctx->uclink_id = 0;
    }
}

static void prvProcess_normal_response(u560_broker_at_context_t *ctx, u560_broker_at_request_t **current, const uint8_t *data, size_t idx) {
    if (ctx->response_len < U560_BROKER_AT_RSP_SIZE - 1) 
    {
        ctx->response_buf[ctx->response_len] = data[idx];
        ctx->response_len++;
        ctx->response_buf[ctx->response_len] = '\0';
        
        if (ctx->usrecv_at_len == 0) 
        {

            if (prvLineIsFinal(ctx->response_buf)) 
            {
                if (prvAppendResponseLine(*current, ctx->response_buf) != U560_AT_BROKER_SUCCESS)
                {
                    U560_BROKER_AT_LOG_ERROR("Failed to append response line");
                    prvCompleteRequest(current, (int)U560_AT_BROKER_ERROR_SERIAL);
                }
                else
                {
                    U560_BROKER_AT_LOG_INFO("[RX] << %s, response_len=%d",
                                           ((*current)->cmd != (const char *)0 &&
                                            (strncmp((*current)->cmd, "AT+CPIN=", 8u) == 0 ||
                                             strncmp((*current)->cmd, "AT+CGAUTH=", 10u) == 0))
                                           ? "<redacted>" : ctx->response_buf,
                                           ctx->response_len);
                    prvCompleteRequest(current, (int)U560_AT_BROKER_SUCCESS);
                    ctx->response_len = 0;
                    // 只清零使用的部分，提高性能
                    memset(ctx->response_buf, 0, ctx->response_len + 1);
                    ctx->uclink_id = 0;
                }

            }
        }
    } 
    else 
    {
        U560_BROKER_AT_LOG_ERROR("Response buffer overflow: %d bytes", ctx->response_len);
        prvResetLineParser(ctx);
        prvCompleteRequest(current, (int)U560_AT_BROKER_ERROR_SERIAL);
        
    }
}
static void prvProcessRxBytes(u560_broker_at_context_t *ctx,
                              u560_broker_at_request_t **current,
                              const uint8_t *buf,
                              size_t len)
{

    if ((ctx == (u560_broker_at_context_t *)0) || (buf == (const uint8_t *)0))
    {
        return;
    }
    if (len > 0) 
    {
        for (size_t j = 0; j < len; j++) 
        {
            if (ctx->usrecv_at_len == 0) 
            {
                prvProcess_mux_header(ctx,buf, &j, len);
                continue;
            }
        
            ctx->usrecv_at_len--;
            if(ctx->usrecv_at_len==0)
            {
                U560_BROKER_AT_LOG_DEBUG("=========recv at string end===============");
            }
            
            if (ctx->uclink_id == 1) 
            {
                // URC处理
                prvProcess_urc_data(ctx,buf, j);
            } 
            else 
            {
                // 普通响应处理
                prvProcess_normal_response(ctx,current,buf, j);
            }
        }
    }

}

static u560_at_broker_result_t prvBeginSendRequest(u560_broker_at_context_t *ctx, u560_broker_at_request_t *request)
{
    /* Include room for a full host command, CR/LF and the terminator. */
    char txbuf[U560_AT_BROKER_COMMAND_SIZE + 2U];
    size_t txlen;
    int ret;

    if ((ctx == (u560_broker_at_context_t *)0) ||
        (request == (u560_broker_at_request_t *)0) ||
        (request->line_id != ctx->line_id) ||
        (request->rxbuf == (char *)0) ||
        (request->rxbuf_size < 2u))
    {
        return U560_AT_BROKER_ERROR_INVALID_PARAM;
    }

    txlen = prvBuildAtFrame(txbuf, sizeof(txbuf), request->cmd);
    if (txlen == 0u)
    {
        return U560_AT_BROKER_ERROR_INVALID_PARAM;
    }

    request->rx_used = 0u;
    request->rxbuf[0] = '\0';
    prvResetRspParser(ctx); 
    U560_BROKER_AT_LOG_INFO("[TX] >> %s, len: %d",
                           (request->cmd != (const char *)0 &&
                            (strncmp(request->cmd, "AT+CPIN=", 8u) == 0 ||
                             strncmp(request->cmd, "AT+CGAUTH=", 10u) == 0))
                           ? "<redacted>" : txbuf,
                           txlen);
    ret = u560_vserial_write(request->line_id, txbuf, txlen, request->timeout_ms);
    if (ret != (int)txlen)
    {
        return U560_AT_BROKER_ERROR_SERIAL;
    }

    return U560_AT_BROKER_SUCCESS;
}

static u560_at_broker_result_t prvExecuteFlush(u560_broker_at_context_t *ctx, u560_broker_at_request_t *request)
{
    if ((ctx == (u560_broker_at_context_t *)0) ||
        (request == (u560_broker_at_request_t *)0) ||
        (request->line_id != ctx->line_id))
    {
        return U560_AT_BROKER_ERROR_INVALID_PARAM;
    }

    prvResetLineParser(ctx);
    u560_vserial_flush_rx(ctx->line_id);
    return U560_AT_BROKER_SUCCESS;
}

static void prvFailQueuedRequests(u560_broker_at_context_t *ctx, int result)
{
    u560_broker_at_request_t *request = (u560_broker_at_request_t *)0;

    if (ctx == (u560_broker_at_context_t *)0)
    {
        return;
    }

    while (xQueueReceive(ctx->queue, &request, 0u) == pdTRUE)
    {
        if (request != (u560_broker_at_request_t *)0)
        {
            request->result = result;
            if (request->done != NULL)
            {
                (void)xSemaphoreGive(request->done);
            }
        }
    }
}


static void prvBrokerAtTask(void *arg)
{
    u560_broker_at_context_t *ctx = (u560_broker_at_context_t *)arg;
    u560_broker_at_request_t *current = (u560_broker_at_request_t *)0;
    TickType_t request_start_tick = 0u;
    uint8_t rxbuf[U560_BROKER_AT_RSP_SIZE];

    if (ctx == (u560_broker_at_context_t *)0)
    {
        U560_BROKER_AT_LOG_ERROR("[BROKER_AT] Invalid context");
        vTaskDelete(NULL);
        return;
    }
    U560_BROKER_AT_LOG_IMPORTANT("[BROKER_AT] Task started");
    prvResetLineParser(ctx);

    memset(ctx->urc_buf, 0, sizeof(ctx->urc_buf));

    for (;;)
    {
        u560_broker_at_request_t *request = (u560_broker_at_request_t *)0;
        uint32_t wait_ms = U560_BROKER_AT_IDLE_WAIT_MS;
        int nread;

        if (ctx->stop_requested != 0u)
        {
            break;
        }

        if ((current == (u560_broker_at_request_t *)0) &&
            (xQueueReceive(ctx->queue, &request, 0u) == pdTRUE))
        {
            if (request == (u560_broker_at_request_t *)0)
            {
                continue;
            }

            if (request->op == U560_BROKER_AT_OP_FLUSH_RX)
            {
                request->result = (int)prvExecuteFlush(ctx, request);
                if (request->done != NULL)
                {
                    (void)xSemaphoreGive(request->done);
                }
                continue;
            }

            request->result = (int)prvBeginSendRequest(ctx, request);
            if (request->result != (int)U560_AT_BROKER_SUCCESS)
            {
                /* A run of SERIAL errors with no success in between means the
                 * TX ring is wedged (e.g. index desync after a PS reset);
                 * force-flush it so the channel can recover without a reboot. */
                if (request->result == (int)U560_AT_BROKER_ERROR_SERIAL)
                {
                    s_tx_error_streak++;
                    if (s_tx_error_streak >= U560_BROKER_AT_TX_FLUSH_STREAK)
                    {
                        U560_BROKER_AT_LOG_ERROR("TX ring wedged after %u serial errors, flush tx",
                                                (unsigned)s_tx_error_streak);
                        u560_vserial_flush_tx(ctx->line_id);
                        s_tx_error_streak = 0u;
                    }
                }
                if (request->done != NULL)
                {
                    (void)xSemaphoreGive(request->done);
                }
                continue;
            }
            s_tx_error_streak = 0u;

            current = request;
            request_start_tick = xTaskGetTickCount();
        }

        if (current != (u560_broker_at_request_t *)0)
        {
            uint32_t elapsed_ms = prvElapsedMs(request_start_tick);
            uint32_t remaining_ms;
            if ((current->timeout_ms == 0u) || (elapsed_ms >= current->timeout_ms))
            {
                prvCompleteRequest(&current, (int)U560_AT_BROKER_ERROR_TIMEOUT);
                prvResetRspParser(ctx);
                continue;
            }

            remaining_ms = current->timeout_ms - elapsed_ms;
            wait_ms = remaining_ms;
            if (wait_ms > current->idle_ms)
            {
                wait_ms = current->idle_ms;
            }
            else if(wait_ms==0)
            {
                wait_ms = 1;
            }
        }

        nread = u560_vserial_read(ctx->line_id, rxbuf, sizeof(rxbuf), wait_ms);
#if 0
        // 打印hex字符串
        if (nread > 0) {
            U560_BROKER_AT_LOG_DEBUG("[BROKER_AT] RX HEX: ");
            for (int i = 0; i < nread; i++) {
                U560_BROKER_AT_LOG_DEBUG("%02x ", rxbuf[i]);
            }
            U560_BROKER_AT_LOG_DEBUG("\n");
        }
#endif
        if (nread < 0)
        {
            if (current != (u560_broker_at_request_t *)0)
            {
                prvCompleteRequest(&current, nread);
                prvResetRspParser(ctx);
            }

            vTaskDelay(pdMS_TO_TICKS(10u));
            continue;
        }

        if (nread > 0)
        {
            prvProcessRxBytes(ctx, &current, rxbuf, (size_t)nread);
        }
    }

    if (current != (u560_broker_at_request_t *)0)
    {
        prvCompleteRequest(&current, -1);
    }

    prvResetLineParser(ctx);
    prvFailQueuedRequests(ctx, -1);

    ctx->task = NULL;
    ctx->stop_requested = 0u;
    vTaskDelete(NULL);
}
static u560_at_broker_result_t prvSubmitRequestWait(u560_broker_at_request_t *request)
{
    if ((request == (u560_broker_at_request_t *)0) ||
        (request->done == NULL) ||
        (!s_at_ctx.initialized ))
    {
        return U560_AT_BROKER_ERROR_INVALID_PARAM;
    }

    if (xQueueSend(s_at_ctx.queue, &request, portMAX_DELAY) != pdPASS)
    {
        return U560_AT_BROKER_ERROR_QUEUE_FULL;
    }

    if (xSemaphoreTake(request->done, portMAX_DELAY) != pdTRUE)
    {
        return U560_AT_BROKER_ERROR_TIMEOUT;
    }

    return (u560_at_broker_result_t)request->result;
}

static TickType_t prvBrokerWaitTicks(uint32_t timeout_ms)
{
    if (timeout_ms == U560_AT_BROKER_WAIT_FOREVER_MS)
    {
        return portMAX_DELAY;
    }

    return pdMS_TO_TICKS(timeout_ms);
}


// Backward compatibility wrapper
u560_at_broker_result_t u560_at_broker_init(void)
{
    if (s_at_ctx.initialized != 0u)
    {
        return U560_AT_BROKER_SUCCESS;
    }
    U560_BROKER_AT_LOG_IMPORTANT("[BROKER_AT] Init");
    memset(&s_at_ctx, 0, sizeof(s_at_ctx));
    s_at_ctx.api_lock = xSemaphoreCreateRecursiveMutex();
    s_at_ctx.queue = xQueueCreate(U560_BROKER_AT_QUEUE_LENGTH,
                                  sizeof(u560_broker_at_request_t *));
    if ((s_at_ctx.api_lock == NULL) ||
        (s_at_ctx.queue == NULL))
    {
        if (s_at_ctx.api_lock != NULL)
        {
            vSemaphoreDelete(s_at_ctx.api_lock);
        }
        if (s_at_ctx.queue != NULL)
        {
            vQueueDelete(s_at_ctx.queue);
        }
        memset(&s_at_ctx, 0, sizeof(s_at_ctx));
        return U560_AT_BROKER_ERROR_MEMORY;
    }

    if (xTaskCreate(prvBrokerAtTask,
                    U560_BROKER_AT_TASK_NAME,
                    U560_BROKER_AT_TASK_STACK,
                    &s_at_ctx,
                    U560_BROKER_AT_TASK_PRIORITY,
                    &s_at_ctx.task) != pdPASS)
    {
        s_at_ctx.task = NULL;
        U560_BROKER_AT_LOG_ERROR("[BROKER_AT] Failed to create task");
        return U560_AT_BROKER_ERROR_MEMORY;
    }

    s_at_ctx.line_id = U560_BROKER_AT_LINE_ID;
    s_at_ctx.initialized = 1u;
    return U560_AT_BROKER_SUCCESS;
}

int u560_is_at_broker_init(void)
{
    return s_at_ctx.initialized;
}

u560_at_broker_result_t u560_at_broker_session_begin(uint32_t timeout_ms)
{
    TickType_t wait_ticks;

    if (!s_at_ctx.initialized)
    {
        return U560_AT_BROKER_ERROR_NOT_INITIALIZED;
    }
    
    wait_ticks = prvBrokerWaitTicks(timeout_ms);
    if (xSemaphoreTakeRecursive(s_at_ctx.api_lock, wait_ticks) != pdTRUE)
    {
        return U560_AT_BROKER_ERROR_TIMEOUT;
    }

    return U560_AT_BROKER_SUCCESS;
}

void u560_at_broker_session_end()
{
    if ((s_at_ctx.initialized != 0u) && (s_at_ctx.api_lock != NULL))
    {
        (void)xSemaphoreGiveRecursive(s_at_ctx.api_lock);
    }
}

void u560_at_broker_set_urc_handler(u560_at_broker_urc_handler_t handler, void *arg)
{
    taskENTER_CRITICAL();
    s_at_ctx.urc_handler = handler;
    s_at_ctx.urc_handler_arg = arg;
    taskEXIT_CRITICAL();
    return ;
}

u560_at_broker_result_t u560_at_broker_flush_rx(int line_id)
{
    u560_broker_at_request_t request;
    u560_at_broker_result_t ret;
    int lock_taken = 0;
    
    if (!s_at_ctx.initialized)
    {
        return U560_AT_BROKER_ERROR_NOT_INITIALIZED;
    }

    if (xSemaphoreTakeRecursive(s_at_ctx.api_lock,
                                prvBrokerWaitTicks(U560_AT_BROKER_WAIT_FOREVER_MS)) != pdTRUE)
    {
        return U560_AT_BROKER_ERROR_TIMEOUT;
    }
    lock_taken = 1;

    if (s_at_ctx.line_id != line_id)
    {
        ret = U560_AT_BROKER_ERROR_INVALID_PARAM;
        goto cleanup;
    }

    memset(&request, 0, sizeof(request));
    request.op = U560_BROKER_AT_OP_FLUSH_RX;
    request.line_id = line_id;
    request.done = xSemaphoreCreateBinary();
    if (request.done == NULL)
    {
        ret = U560_AT_BROKER_ERROR_MEMORY;
        goto cleanup;
    }

    ret = prvSubmitRequestWait(&request);
    vSemaphoreDelete(request.done);
cleanup:
    if (lock_taken != 0)
    {
        (void)xSemaphoreGiveRecursive(s_at_ctx.api_lock);
    }
    return ret;
}

u560_at_broker_result_t u560_at_broker_send_wait(int line_id,
                             const char *cmd,
                             uint32_t timeout_ms,
                             uint32_t idle_ms,
                             char *rxbuf,
                             size_t rxbuf_size)
{
    u560_broker_at_request_t request;
    u560_at_broker_result_t ret;

    if ((cmd == (const char *)0) ||
        (rxbuf == (char *)0) ||
        (rxbuf_size < 2u))
    {
        return -1;
    }
    if( s_modem_available == 2u )
    {
        return U560_AT_BROKER_ERROR_MODEM_UNAVAILABLE;
    }
    ret = u560_at_broker_session_begin(U560_AT_BROKER_WAIT_FOREVER_MS);
    if (ret != 0)
    {
        return ret;
    }

    memset(&request, 0, sizeof(request));
    request.op = U560_BROKER_AT_OP_SEND_WAIT;
    request.line_id = line_id;
    request.cmd = cmd;
    request.timeout_ms = timeout_ms;
    request.idle_ms = idle_ms;
    request.rxbuf = rxbuf;
    request.rxbuf_size = rxbuf_size;
    (void)prvInferExpectedHead(cmd, request.expected_head, sizeof(request.expected_head));
    request.done = xSemaphoreCreateBinary();
    if (request.done == NULL)
    {
        u560_at_broker_session_end();
        return -1;
    }

    ret = prvSubmitRequestWait(&request);
    vSemaphoreDelete(request.done);
    u560_at_broker_session_end();
    return ret;
}
int u560_broker_at_response_ok(const char *buf)
{
    return (buf != (const char *)0) &&
           ((strstr(buf, "OK") != (const char *)0) ||
            (strstr(buf, "CONNECT") != (const char *)0));
}

int u560_broker_at_response_error(const char *buf)
{
    return (buf != (const char *)0) &&
           ((strstr(buf, "ERROR") != (const char *)0) ||
            (strstr(buf, "+CME ERROR") != (const char *)0) ||
            (strstr(buf, "+CMS ERROR") != (const char *)0));
}

int u560_broker_at_response_ready(const char *buf)
{
    return (buf != (const char *)0) && (strstr(buf, "READY") != (const char *)0);
}

int u560_broker_at_response_registered(const char *buf)
{
    return (buf != (const char *)0) &&
           ((strstr(buf, ",1") != (const char *)0) ||
            (strstr(buf, ",5") != (const char *)0));
}

/* Two-step AT+CMGS PDU send.
 * Acquires the broker lock, suspends the AT task to own the serial port,
 * sends AT+CMGS=<pdu_len>\r\n, parses MUX-framed RX to find the '>' prompt,
 * then sends PDU+Ctrl-Z and waits for OK/ERROR in MUX-framed responses.
 * Returns U560_AT_BROKER_SUCCESS on successful send. */
u560_at_broker_result_t u560_at_broker_cmgs(int line_id,
                                            int pdu_len,
                                            const char *pdu_hex,
                                            uint32_t send_timeout_ms,
                                            char *rxbuf,
                                            size_t rxbuf_size)
{
    char cmd_buf[32];
    uint8_t raw[64];
    int n;
    int found_prompt = 0;
    int got_error = 0;
    int ok = 0;
    TickType_t t0;
    int rxpos = 0;
    int i;
    char prompt_buf[32];
    int prompt_buf_pos;

    /* MUX frame parser state:
     * All RX data from the modem is wrapped in 8-byte MUX headers:
     *   magic[4] = 0x9F x4, link_id, reserved, data_len(big-endian, 2 bytes)
     * AT responses are on link_id != 1 */
    uint8_t mhdr[U560_BROKER_AT_MUX_HEAD_SIZE];
    int mhdr_pos;
    int mdata_rem;
    int mlid;

    if (!s_at_ctx.initialized || pdu_hex == NULL || rxbuf == NULL || rxbuf_size < 2u)
    {
        return U560_AT_BROKER_ERROR_INVALID_PARAM;
    }

    if (xSemaphoreTakeRecursive(s_at_ctx.api_lock, pdMS_TO_TICKS(5000u)) != pdTRUE)
    {
        return U560_AT_BROKER_ERROR_TIMEOUT;
    }

    /* Suspend broker task so we exclusively own the serial port */
    if (s_at_ctx.task != NULL)
    {
        vTaskSuspend(s_at_ctx.task);
    }
    u560_vserial_flush_rx(line_id);

    /* Step 1: send AT+CMGS=<n>\r\n */
    snprintf(cmd_buf, sizeof(cmd_buf), "AT+CMGS=%d\r\n", pdu_len);
    U560_BROKER_AT_LOG_INFO("[CMGS] TX >> %s", cmd_buf);
    n = u560_vserial_write(line_id, cmd_buf, strlen(cmd_buf), 500u);
    if (n < (int)strlen(cmd_buf))
    {
        U560_BROKER_AT_LOG_ERROR("[CMGS] TX failed: AT+CMGS=%d", pdu_len);
        goto done;
    }

    /* Step 2: parse MUX frames, wait up to 2 s for '>' or ERROR on AT channel.
     * Hard cap at 2000 ms regardless of send_timeout_ms — the modem must issue
     * the '>' prompt within the AT spec window (TS 27.005 §3.4.1).  Bail out
     * immediately if ERROR is received instead. */
    mhdr_pos = 0; mdata_rem = 0; mlid = 0;
    prompt_buf_pos = 0;
    memset(prompt_buf, 0, sizeof(prompt_buf));
    t0 = xTaskGetTickCount();
    while (prvElapsedMs(t0) < 2000u && !found_prompt && !got_error)
    {
        n = u560_vserial_read(line_id, raw, sizeof(raw), 100u);
        for (i = 0; i < n && !found_prompt && !got_error; i++)
        {
            uint8_t ch = raw[i];
            if (mdata_rem == 0)
            {
                /* Accumulate MUX header bytes */
                mhdr[mhdr_pos++] = ch;
                if (mhdr_pos == U560_BROKER_AT_MUX_HEAD_SIZE)
                {
                    mhdr_pos = 0;
                    if (mhdr[0] == MUX_MAGIC_BYTE && mhdr[1] == MUX_MAGIC_BYTE &&
                        mhdr[2] == MUX_MAGIC_BYTE && mhdr[3] == MUX_MAGIC_BYTE)
                    {
                        mlid      = (int)mhdr[4];
                        mdata_rem = (int)(((uint16_t)mhdr[6] << 8) | (uint16_t)mhdr[7]);
                        U560_BROKER_AT_LOG_INFO("[CMGS] MUX hdr: link=%d data_len=%d", mlid, mdata_rem);
                    }
                    else
                    {
                        U560_BROKER_AT_LOG_WARN("[CMGS] step2 bad MUX magic: %02X %02X %02X %02X",
                                               mhdr[0], mhdr[1], mhdr[2], mhdr[3]);
                    }
                }
            }
            else
            {
                mdata_rem--;
                if (mlid != 1)
                {
                    if (ch == '>')
                    {
                        found_prompt = 1;
                    }
                    /* Accumulate into prompt_buf to detect ERROR responses */
                    if (prompt_buf_pos < (int)sizeof(prompt_buf) - 1)
                    {
                        prompt_buf[prompt_buf_pos++] = (char)ch;
                        prompt_buf[prompt_buf_pos]   = '\0';
                    }
                    if (strstr(prompt_buf, "ERROR") != NULL)
                    {
                        got_error = 1;
                    }
                }
            }
        }
    }

    if (got_error)
    {
        U560_BROKER_AT_LOG_ERROR("[CMGS] modem returned ERROR to AT+CMGS, elapsed=%ums rx=%s",
                                (unsigned)prvElapsedMs(t0), prompt_buf);
        goto done;
    }
    if (!found_prompt)
    {
        U560_BROKER_AT_LOG_ERROR("[CMGS] prompt '>' not found, elapsed=%ums", (unsigned)prvElapsedMs(t0));
        goto done;
    }

    /* Step 3: send PDU hex + Ctrl-Z.  The caller (mifi_cgi_sms_send_handler)
     * has already appended Ctrl-Z (0x1A) to pdu_hex and incremented pdu_len,
     * here write the buffer directly.
     * The AT line uses tx_mode=1 (line mode): TX interrupt is only raised on
     * '\n'.  Ctrl-Z has no '\n', so kick TX manually afterwards. */
    U560_BROKER_AT_LOG_INFO("[CMGS] PDU TX pdu_len=%d, pdu_hex strlen=%d", pdu_len, (unsigned)strlen(pdu_hex));
    (void)u560_vserial_write(line_id, pdu_hex, strlen(pdu_hex), 2000u);
    u560_vserial_kick_tx(line_id);

    /* Step 4: parse MUX frames, wait for OK or ERROR on AT channel */
    memset(rxbuf, 0, rxbuf_size);
    mhdr_pos = 0; mdata_rem = 0; mlid = 0;
    t0 = xTaskGetTickCount();
    while (prvElapsedMs(t0) < send_timeout_ms)
    {
        n = u560_vserial_read(line_id, raw, sizeof(raw), 200u);
        for (i = 0; i < n; i++)
        {
            uint8_t ch = raw[i];
            if (mdata_rem == 0)
            {
                mhdr[mhdr_pos++] = ch;
                if (mhdr_pos == U560_BROKER_AT_MUX_HEAD_SIZE)
                {
                    mhdr_pos = 0;
                    if (mhdr[0] == MUX_MAGIC_BYTE && mhdr[1] == MUX_MAGIC_BYTE &&
                        mhdr[2] == MUX_MAGIC_BYTE && mhdr[3] == MUX_MAGIC_BYTE)
                    {
                        mlid      = (int)mhdr[4];
                        mdata_rem = (int)(((uint16_t)mhdr[6] << 8) | (uint16_t)mhdr[7]);
                        U560_BROKER_AT_LOG_INFO("[CMGS] step4 MUX hdr: link=%d data_len=%d",
                                               mlid, mdata_rem);
                    }
                }
            }
            else
            {
                mdata_rem--;
                if (mlid != 1 && rxpos < (int)rxbuf_size - 1)
                {
                    rxbuf[rxpos++] = (char)ch;
                    rxbuf[rxpos]   = '\0';
                }
            }
        }
        if (rxpos > 0)
        {
            if (strstr(rxbuf, "OK")    != NULL) { ok = 1; break; }
            if (strstr(rxbuf, "ERROR") != NULL) { ok = 0; break; }
        }
    }
    U560_BROKER_AT_LOG_WARN("[CMGS] result=%d elapsed=%ums rx=%s",
                           ok, (unsigned)prvElapsedMs(t0), rxbuf);

done:
    if (s_at_ctx.task != NULL)
    {
        vTaskResume(s_at_ctx.task);
    }
    (void)xSemaphoreGiveRecursive(s_at_ctx.api_lock);
    return ok ? U560_AT_BROKER_SUCCESS : (u560_at_broker_result_t)U560_AT_BROKER_ERROR_SERIAL;
}



/* Two-step AT+CMGW PDU write to SIM.
 * Identical flow to u560_at_broker_cmgs but sends AT+CMGW=<pdu_len>,<stat>
 * and expects +CMGW: <index> / OK in the response. */
u560_at_broker_result_t u560_at_broker_cmgw(int line_id,
                                            int pdu_len,
                                            const char *pdu_hex,
                                            int stat,
                                            uint32_t send_timeout_ms,
                                            char *rxbuf,
                                            size_t rxbuf_size)
{
    char cmd_buf[32];
    uint8_t raw[64];
    int n;
    int found_prompt = 0;
    int got_error = 0;
    int ok = 0;
    TickType_t t0;
    int rxpos = 0;
    int i;
    char prompt_buf[32];
    int prompt_buf_pos;
    uint8_t mhdr[U560_BROKER_AT_MUX_HEAD_SIZE];
    int mhdr_pos;
    int mdata_rem;
    int mlid;

    if (!s_at_ctx.initialized || pdu_hex == NULL || rxbuf == NULL || rxbuf_size < 2u)
        return U560_AT_BROKER_ERROR_INVALID_PARAM;

    if (xSemaphoreTakeRecursive(s_at_ctx.api_lock, pdMS_TO_TICKS(5000u)) != pdTRUE)
        return U560_AT_BROKER_ERROR_TIMEOUT;

    if (s_at_ctx.task != NULL) vTaskSuspend(s_at_ctx.task);
    u560_vserial_flush_rx(line_id);

    /* Step 1: AT+CMGW=<pdu_len>,<stat>\r\n */
    snprintf(cmd_buf, sizeof(cmd_buf), "AT+CMGW=%d,%d\r\n", pdu_len, stat);
    U560_BROKER_AT_LOG_INFO("[CMGW] TX >> %s", cmd_buf);
    n = u560_vserial_write(line_id, cmd_buf, strlen(cmd_buf), 500u);
    if (n < (int)strlen(cmd_buf))
    {
        U560_BROKER_AT_LOG_ERROR("[CMGW] TX failed: AT+CMGW=%d,%d", pdu_len, stat);
        goto cmgw_done;
    }

    /* Step 2: wait for '>' prompt (up to 2 s) */
    mhdr_pos = 0; mdata_rem = 0; mlid = 0;
    prompt_buf_pos = 0;
    memset(prompt_buf, 0, sizeof(prompt_buf));
    t0 = xTaskGetTickCount();
    while (prvElapsedMs(t0) < 2000u && !found_prompt && !got_error)
    {
        n = u560_vserial_read(line_id, raw, sizeof(raw), 100u);
        for (i = 0; i < n && !found_prompt && !got_error; i++)
        {
            uint8_t ch = raw[i];
            if (mdata_rem == 0)
            {
                mhdr[mhdr_pos++] = ch;
                if (mhdr_pos == U560_BROKER_AT_MUX_HEAD_SIZE)
                {
                    mhdr_pos = 0;
                    if (mhdr[0] == MUX_MAGIC_BYTE && mhdr[1] == MUX_MAGIC_BYTE &&
                        mhdr[2] == MUX_MAGIC_BYTE && mhdr[3] == MUX_MAGIC_BYTE)
                    {
                        mlid      = (int)mhdr[4];
                        mdata_rem = (int)(((uint16_t)mhdr[6] << 8) | (uint16_t)mhdr[7]);
                    }
                    else { mhdr_pos = 0; }
                }
            }
            else
            {
                mdata_rem--;
                if (mlid != 1)
                {
                    if (ch == '>') found_prompt = 1;
                    if (prompt_buf_pos < (int)sizeof(prompt_buf) - 1)
                    { prompt_buf[prompt_buf_pos++] = (char)ch; prompt_buf[prompt_buf_pos] = '\0'; }
                    if (strstr(prompt_buf, "ERROR") != NULL) got_error = 1;
                }
            }
        }
    }
    if (got_error || !found_prompt)
    {
        U560_BROKER_AT_LOG_ERROR("[CMGW] prompt not found or ERROR, elapsed=%ums rx=%s",
                                (unsigned)prvElapsedMs(t0), prompt_buf);
        goto cmgw_done;
    }

    /* Step 3: send PDU hex + Ctrl-Z */
    U560_BROKER_AT_LOG_INFO("[CMGW] PDU TX pdu_len=%d", pdu_len);
    (void)u560_vserial_write(line_id, pdu_hex, strlen(pdu_hex), 2000u);
    u560_vserial_kick_tx(line_id);

    /* Step 4: wait for OK / ERROR */
    memset(rxbuf, 0, rxbuf_size);
    mhdr_pos = 0; mdata_rem = 0; mlid = 0;
    t0 = xTaskGetTickCount();
    while (prvElapsedMs(t0) < send_timeout_ms)
    {
        n = u560_vserial_read(line_id, raw, sizeof(raw), 200u);
        for (i = 0; i < n; i++)
        {
            uint8_t ch = raw[i];
            if (mdata_rem == 0)
            {
                mhdr[mhdr_pos++] = ch;
                if (mhdr_pos == U560_BROKER_AT_MUX_HEAD_SIZE)
                {
                    mhdr_pos = 0;
                    if (mhdr[0] == MUX_MAGIC_BYTE && mhdr[1] == MUX_MAGIC_BYTE &&
                        mhdr[2] == MUX_MAGIC_BYTE && mhdr[3] == MUX_MAGIC_BYTE)
                    {
                        mlid      = (int)mhdr[4];
                        mdata_rem = (int)(((uint16_t)mhdr[6] << 8) | (uint16_t)mhdr[7]);
                    }
                }
            }
            else
            {
                mdata_rem--;
                if (mlid != 1 && rxpos < (int)rxbuf_size - 1)
                { rxbuf[rxpos++] = (char)ch; rxbuf[rxpos] = '\0'; }
            }
        }
        if (rxpos > 0)
        {
            if (strstr(rxbuf, "OK")    != NULL) { ok = 1; break; }
            if (strstr(rxbuf, "ERROR") != NULL) { ok = 0; break; }
        }
    }
    U560_BROKER_AT_LOG_WARN("[CMGW] result=%d elapsed=%ums rx=%s",
                           ok, (unsigned)prvElapsedMs(t0), rxbuf);

cmgw_done:
    if (s_at_ctx.task != NULL) vTaskResume(s_at_ctx.task);
    (void)xSemaphoreGiveRecursive(s_at_ctx.api_lock);
    return ok ? U560_AT_BROKER_SUCCESS : (u560_at_broker_result_t)U560_AT_BROKER_ERROR_SERIAL;
}

int u560_broker_at_extract_imsi(const char *resp, char *out, size_t out_len)
{
    const char *p = resp;

    if ((resp == (const char *)0) || (out == (char *)0) || (out_len == 0u))
    {
        return -1;
    }

    while (*p != '\0')
    {
        const char *start;
        size_t len;

        while ((*p != '\0') && !isdigit((unsigned char)*p))
        {
            p++;
        }

        if (*p == '\0')
        {
            break;
        }

        start = p;
        while (isdigit((unsigned char)*p))
        {
            p++;
        }

        len = (size_t)(p - start);
        if ((len >= 10u) && (len < out_len))
        {
            memcpy(out, start, len);
            out[len] = '\0';
            return 0;
        }
    }

    return -1;
}

int u560_broker_at_extract_cgpaddr(const char *resp, char *out, size_t out_len)
{
    const char *start;
    const char *end;
    size_t len;

    if ((resp == (const char *)0) || (out == (char *)0) || (out_len == 0u))
    {
        return -1;
    }

    start = strstr(resp, "+CGPADDR:");
    if (start == (const char *)0)
    {
        return -1;
    }

    start = strchr(start, '"');
    if (start == (const char *)0)
    {
        return -1;
    }

    start++;
    end = strchr(start, '"');
    if (end == (const char *)0)
    {
        return -1;
    }

    len = (size_t)(end - start);
    if ((len == 0u) || (len >= out_len))
    {
        return -1;
    }

    memcpy(out, start, len);
    out[len] = '\0';
    return 0;
}
