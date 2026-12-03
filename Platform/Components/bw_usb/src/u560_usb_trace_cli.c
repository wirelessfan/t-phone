/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_usb_trace_cli.c
Description : CLI transport over the USB trace channel.
History:
***************************************************************************/

#include "u560_usb_trace_cli.h"

#if ENABLE_U560_CLI && defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1) && \
    defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)

#include <ctype.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include "bsp_cache.h"
#include "cli_app.h"
#include "usb_trace_if.h"
#include "usb_ch9.h"
#include "usb_wrapper.h"

#define U560_USB_TRACE_CLI_TASK_STACK   (configMINIMAL_STACK_SIZE * 4u)
#define U560_USB_TRACE_CLI_TASK_PRIO    3u
#define U560_USB_TRACE_CLI_INPUT_MAX    96u
#define U560_USB_TRACE_CLI_RX_BUF_SIZE  256u
#define U560_USB_TRACE_CLI_TX_BUF_SIZE  1024u
#define U560_USB_TRACE_CLI_TX_TIMEOUTMS 1000u

static TaskHandle_t s_trace_cli_task;
static QueueHandle_t s_trace_cli_rx;
static uint8_t s_trace_cli_tx_buf[U560_USB_TRACE_CLI_TX_BUF_SIZE] __attribute__((aligned(64)));
static volatile uint32_t s_trace_cli_tx_busy;
static volatile uint32_t s_trace_cli_reset_pending;
static volatile uint32_t s_trace_cli_started;

static int32_t prvTraceCliTxDone(void *pPara, uint8_t usbInitState, uint8_t isInIsr);
static void prvTraceCliTask(void *arg);
static int prvTraceCliSend(const char *data, uint32_t len);
static void prvTraceCliWrite(void *ctx, const char *data, unsigned long len);
static int prvTraceCliHandleLocalModeCommand(const char *line);

static int32_t prvTraceCliTxDone(void *pPara, uint8_t usbInitState, uint8_t isInIsr)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    TaskHandle_t wait_task;
    UBaseType_t saved_mask;

    (void)pPara;
    (void)usbInitState;

    wait_task = s_trace_cli_task;
    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    s_trace_cli_tx_busy = 0u;
    if (u560_usb_trace_get_owner() == U560_TRACE_VCP_OWNER_SIMPLECLI)
    {
        u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
    }
    if (UsbHandleInfo.pUsbTransDoneCb == prvTraceCliTxDone)
    {
        UsbHandleInfo.pUsbTransDoneCb = NULL;
        UsbHandleInfo.pPara = NULL;
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);

    if (wait_task != NULL)
    {
        if (isInIsr != 0u)
        {
            vTaskNotifyGiveFromISR(wait_task, &xHigherPriorityTaskWoken);
            portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
        }
        else
        {
            xTaskNotifyGive(wait_task);
        }
    }

    return 0;
}

static int prvTraceCliSend(const char *data, uint32_t len)
{
    TickType_t start_tick;

    if ((data == NULL) || (len == 0u))
    {
        return -1;
    }

    if ((u560_usb_trace_vcp_mode_get() != U560_USB_TRACE_VCP_MODE_SIMPLE) ||
        (UsbInstance.PrivateData == NULL))
    {
        return -2;
    }

    if (len > U560_USB_TRACE_CLI_TX_BUF_SIZE)
    {
        return -3;
    }

    taskENTER_CRITICAL();
    if ((u560_usb_trace_get_owner() != U560_TRACE_VCP_OWNER_NONE) &&
        (u560_usb_trace_get_owner() != U560_TRACE_VCP_OWNER_SIMPLECLI))
    {
        taskEXIT_CRITICAL();
        return -4;
    }
    if (s_trace_cli_tx_busy != 0u)
    {
        taskEXIT_CRITICAL();
        return -5;
    }
    u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_SIMPLECLI);
    taskEXIT_CRITICAL();

    memcpy(s_trace_cli_tx_buf, data, len);
    bsp_dcache_clean_range((uintptr_t)s_trace_cli_tx_buf, (size_t)len);

    UsbHandleInfo.pUsbTransDoneCb = prvTraceCliTxDone;
    UsbHandleInfo.pPara = NULL;
    s_trace_cli_tx_busy = 1u;
    if (EpBufferSend(UsbInstance.PrivateData, USB_TRACE_IN_EP, s_trace_cli_tx_buf, len) != 0)
    {
        taskENTER_CRITICAL();
        s_trace_cli_tx_busy = 0u;
        if (u560_usb_trace_get_owner() == U560_TRACE_VCP_OWNER_SIMPLECLI)
        {
            u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
        }
        if (UsbHandleInfo.pUsbTransDoneCb == prvTraceCliTxDone)
        {
            UsbHandleInfo.pUsbTransDoneCb = NULL;
            UsbHandleInfo.pPara = NULL;
        }
        taskEXIT_CRITICAL();
        return -6;
    }

    start_tick = xTaskGetTickCount();
    while (s_trace_cli_tx_busy != 0u)
    {
        if ((xTaskGetTickCount() - start_tick) >= pdMS_TO_TICKS(U560_USB_TRACE_CLI_TX_TIMEOUTMS))
        {
            return -7;
        }
        (void)ulTaskNotifyTake(pdTRUE, 1u);
    }

    return 0;
}

static void prvTraceCliWrite(void *ctx, const char *data, unsigned long len)
{
    (void)ctx;
    (void)prvTraceCliSend(data, (uint32_t)len);
}

static int prvTraceCliHandleLocalModeCommand(const char *line)
{
    if (line == NULL)
    {
        return 0;
    }

    if ((strcmp(line, "cplog-mode cplog") == 0) ||
        (strcmp(line, "cplog-mode trace") == 0))
    {
        prvTraceCliWrite(NULL, "cplog-mode: cplog\r\n", 19u);
        (void)u560_usb_trace_vcp_mode_set(U560_USB_TRACE_VCP_MODE_CPLOG);
        return 1;
    }

    return 0;
}

static void prvTraceCliTask(void *arg)
{
    char ch;
    char input[U560_USB_TRACE_CLI_INPUT_MAX];
    size_t input_len = 0u;
    uint32_t banner_sent = 0u;

    (void)arg;
    memset(input, 0, sizeof(input));

    for (;;)
    {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if ((s_trace_cli_reset_pending != 0u) && (s_trace_cli_rx != NULL))
        {
            (void)xQueueReset(s_trace_cli_rx);
            s_trace_cli_reset_pending = 0u;
            input_len = 0u;
            banner_sent = 0u;
        }

        if (u560_usb_trace_vcp_mode_get() != U560_USB_TRACE_VCP_MODE_SIMPLE)
        {
            continue;
        }

        while ((s_trace_cli_rx != NULL) &&
               (xQueueReceive(s_trace_cli_rx, &ch, 0u) == pdTRUE))
        {
            if (banner_sent == 0u)
            {
                cli_app_emit_banner(prvTraceCliWrite, NULL);
                cli_app_emit_prompt(prvTraceCliWrite, NULL);
                banner_sent = 1u;
            }

            if ((ch == '\r') || (ch == '\n'))
            {
                prvTraceCliWrite(NULL, "\r\n", 2u);
                input[input_len] = '\0';
                if (input_len > 0u)
                {
                    if (prvTraceCliHandleLocalModeCommand(input) == 0)
                    {
                        cli_app_process_line(prvTraceCliWrite, NULL, input);
                    }
                }
                input_len = 0u;
                if (u560_usb_trace_vcp_mode_get() == U560_USB_TRACE_VCP_MODE_SIMPLE)
                {
                    cli_app_emit_prompt(prvTraceCliWrite, NULL);
                }
                continue;
            }

            if ((ch == '\b') || (ch == 0x7Fu))
            {
                if (input_len > 0u)
                {
                    input_len--;
                    prvTraceCliWrite(NULL, "\b \b", 3u);
                }
                continue;
            }

            if (isprint((unsigned char)ch) && (input_len < (sizeof(input) - 1u)))
            {
                input[input_len++] = ch;
                prvTraceCliWrite(NULL, &ch, 1u);
            }
        }
    }
}

int u560_usb_trace_cli_init(void)
{
    if (s_trace_cli_started != 0u)
    {
        return 0;
    }

    s_trace_cli_rx = xQueueCreate(U560_USB_TRACE_CLI_RX_BUF_SIZE, sizeof(uint8_t));
    if (s_trace_cli_rx == NULL)
    {
        return -1;
    }

    if (xTaskCreate(prvTraceCliTask,
                    "usb_cli",
                    U560_USB_TRACE_CLI_TASK_STACK,
                    NULL,
                    U560_USB_TRACE_CLI_TASK_PRIO,
                    &s_trace_cli_task) != pdPASS)
    {
        s_trace_cli_rx = NULL;
        return -1;
    }

    s_trace_cli_started = 1u;
    s_trace_cli_reset_pending = 1u;
    return 0;
}

void u560_usb_trace_cli_on_rx_from_isr(const uint8_t *buf, uint32_t len)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    if ((buf == NULL) || (len == 0u) || (s_trace_cli_rx == NULL))
    {
        return;
    }

    while (len > 0u)
    {
        if (xQueueSendFromISR(s_trace_cli_rx, buf, &xHigherPriorityTaskWoken) != pdTRUE)
        {
            break;
        }
        buf++;
        len--;
    }
    if (s_trace_cli_task != NULL)
    {
        vTaskNotifyGiveFromISR(s_trace_cli_task, &xHigherPriorityTaskWoken);
    }
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void u560_usb_trace_cli_on_mode_change(u560_usb_trace_vcp_mode_t mode)
{
    (void)mode;
    s_trace_cli_reset_pending = 1u;

    taskENTER_CRITICAL();
    if ((s_trace_cli_tx_busy == 0u) &&
        (u560_usb_trace_get_owner() == U560_TRACE_VCP_OWNER_SIMPLECLI))
    {
        u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
        if (UsbHandleInfo.pUsbTransDoneCb == prvTraceCliTxDone)
        {
            UsbHandleInfo.pUsbTransDoneCb = NULL;
            UsbHandleInfo.pPara = NULL;
        }
    }
    taskEXIT_CRITICAL();

    if (s_trace_cli_task != NULL)
    {
        xTaskNotifyGive(s_trace_cli_task);
    }
}

void u560_usb_trace_cli_on_usb_disconnect_from_isr(void)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    UBaseType_t saved_mask;

    s_trace_cli_reset_pending = 1u;

    saved_mask = taskENTER_CRITICAL_FROM_ISR();
    if ((s_trace_cli_tx_busy == 0u) &&
        (u560_usb_trace_get_owner() == U560_TRACE_VCP_OWNER_SIMPLECLI))
    {
        u560_usb_trace_set_owner(U560_TRACE_VCP_OWNER_NONE);
        if (UsbHandleInfo.pUsbTransDoneCb == prvTraceCliTxDone)
        {
            UsbHandleInfo.pUsbTransDoneCb = NULL;
            UsbHandleInfo.pPara = NULL;
        }
    }
    taskEXIT_CRITICAL_FROM_ISR(saved_mask);

    if (s_trace_cli_task != NULL)
    {
        vTaskNotifyGiveFromISR(s_trace_cli_task, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

#else

int u560_usb_trace_cli_init(void)
{
    return 0;
}

void u560_usb_trace_cli_on_rx_from_isr(const uint8_t *buf, uint32_t len)
{
    (void)buf;
    (void)len;
}

void u560_usb_trace_cli_on_mode_change(u560_usb_trace_vcp_mode_t mode)
{
    (void)mode;
}

void u560_usb_trace_cli_on_usb_disconnect_from_isr(void)
{
}

#endif
