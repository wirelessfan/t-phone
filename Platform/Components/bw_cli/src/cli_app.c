/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : cli_app.c
Description : FreeRTOS command line startup and command registration.
History:
***************************************************************************/

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "portable.h"
#include "semphr.h"
#include "task.h"

#include "FreeRTOS_CLI.h"
#include "ap_version.h"
#include "basic_io.h"
#include "board_config.h"
#include "cli_app.h"
#include "sys_monitor.h"
#include "soc_reset.h"
#include "mem_share.h"

#include "bsp_uart.h"
#include "crash_diag.h"
#include "tick_diag.h"
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "u560_mod.h"
#include "ap_sleep_ctrl.h"
#include "ap_sleep_cli.h"
#endif
#include "u560_5gnet.h"
#include "u560_fast_nat.h"
#include "u560_task_profile_diag.h"
#include "uni_netbuf.h"
#include "virtio_transport.h"
#include "virtio_netif.h"
#include "u560_cp_idle_tx_diag.h"

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
#include "dw_usb2_reg.h"
#include "usb_cdc_handle.h"
#include "usb_ch9.h"
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
#include "usb_trace_if.h"
#include "u560_cplog_trace_relay.h"
#endif
#endif

/* Stack depth is in StackType_t units. */
#define CLI_TASK_STACK_DEPTH      (configMINIMAL_STACK_SIZE * 4u)
#define CLI_TASK_PRIORITY         3u
#define CLI_UART_TX_BURST_SIZE    64u
#define CLI_UART_TX_PAUSE_TICKS   1u
#define CLI_WIFI_LOSS_POLL_MS     10000u
#define TOP_TASK_STACK_DEPTH      2048u
#define TOP_TASK_PRIORITY         (tskIDLE_PRIORITY + 1u)
#define TOP_MAX_TASKS             40u
#define TOP_DEFAULT_PERIOD_MS     1000u

typedef struct
{
    char name[configMAX_TASK_NAME_LEN];
    TaskHandle_t handle;
    eTaskState state;
    UBaseType_t priority;
    configSTACK_DEPTH_TYPE stack_high_water_mark;
    UBaseType_t task_number;
} task_stats_entry_t;

static TaskHandle_t s_cli_task_handle;
static SemaphoreHandle_t s_cli_lock;
static cli_app_write_fn_t s_cli_command_write;
static void *s_cli_command_ctx;
static char *s_cli_command_output;
static TaskHandle_t s_cli_command_task;
static unsigned long s_cli_uart_tx_burst_bytes;
static task_stats_entry_t *s_task_stats_tasks;
static UBaseType_t s_task_stats_count;
static UBaseType_t s_task_stats_index;
static TaskHandle_t s_top_task_handle;
static volatile uint32_t s_top_enabled;
static volatile uint32_t s_top_period_ms;
static TaskStatus_t s_top_prev_tasks[TOP_MAX_TASKS];
static TaskStatus_t s_top_curr_tasks[TOP_MAX_TASKS];

typedef enum
{
    U560_PANIC_TEST_ASSERT = 0,
    U560_PANIC_TEST_ABORT,
    U560_PANIC_TEST_UNDEF,
    U560_PANIC_TEST_PABORT,
    U560_PANIC_TEST_DABORT,
    U560_PANIC_TEST_BACKTRACE
} u560_panic_test_mode_t;

static BaseType_t prvTaskStatsCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvUptimeCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvClockDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvVersionCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvPanicTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvVirtioDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvCpIdleTxCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvFastNatDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvTickCliCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvTopCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvVtickShowCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvTaskProfCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvHeapStatsCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvResetCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvRebootCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvSysMonitorCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvCliParameterEquals(const char *parameter, BaseType_t parameter_len, const char *expected);
static void prvCliWriteUart(void *ctx, const char *data, unsigned long len);
static void prvCliWriteString(const char *str);
static const char *prvCliCanonicalizeLine(const char *input, char *scratch, size_t scratch_len);
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
static BaseType_t prvUsbDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static const char *prvUsbVcpStateName(uint32_t state);
static const char *prvUsbProfileName(int profile);
static const char *prvUsbModeName(usb_device_mode_t mode);
static const char *prvUsbSpeedName(uint32_t speed);
static const char *prvUsbDeviceStateName(uint32_t state);
static const char *prvUsbEp0StateName(uint32_t state);
static const char *prvUsbResetStateName(uint32_t state);
static const char *prvUsbOsName(uint32_t os);
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
static BaseType_t prvCplogModeCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvCplogDumpCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static const char *prvTraceVcpOwnerName(u560_trace_vcp_owner_t owner);
#endif
#endif
static void __attribute__((noinline)) prvPanicTestStart(u560_panic_test_mode_t mode);
static void __attribute__((noinline)) prvPanicTestLevel1(u560_panic_test_mode_t mode);
static void __attribute__((noinline)) prvPanicTestLevel2(u560_panic_test_mode_t mode);
static void __attribute__((noinline)) prvPanicTestLevel3(u560_panic_test_mode_t mode);
static void __attribute__((noinline)) prvPanicTestTrigger(u560_panic_test_mode_t mode);
static void prvCliTask(void *pvParameters);
static void prvTopTask(void *pvParameters);

static const CLI_Command_Definition_t xTaskStatsCommand =
{
    "task-stats",
    "task-stats:\r\n Show task state and stack watermark\r\n",
    prvTaskStatsCommand,
    0
};

static const CLI_Command_Definition_t xUptimeCommand =
{
    "uptime",
    "uptime:\r\n Show scheduler tick counter\r\n",
    prvUptimeCommand,
    0
};

static const CLI_Command_Definition_t xClockDiagCommand =
{
    "clk-diag",
    "clk-diag:\r\n Show U560 UART and generic timer clock diagnostics\r\n",
    prvClockDiagCommand,
    0
};

static const CLI_Command_Definition_t xVersionCommand =
{
    "version",
    "version:\r\n Show AP and CP firmware versions\r\n",
    prvVersionCommand,
    0
};

static const CLI_Command_Definition_t xVirtioDiagCommand =
{
    "virtio-diag",
    "virtio-diag:\r\n Show virtio queue profile and transit/normal uni-netbuf pool usage\r\n",
    prvVirtioDiagCommand,
    0
};

static const CLI_Command_Definition_t xCpIdleTxCommand =
{
    "cp-idle-tx",
    "cp-idle-tx [clear]:\r\n Show recent AP->CP packets observed while CP RRC is NR_IDLE/LTE_IDLE\r\n",
    prvCpIdleTxCommand,
    -1
};

static const CLI_Command_Definition_t xFastNatDiagCommand =
{
    "fastnat-diag",
    "fastnat-diag [enable|disable|reset]:\r\n Control and show U560 fast NAT counters\r\n",
    prvFastNatDiagCommand,
    -1
};

static const CLI_Command_Definition_t xTickCliCommand =
{
    "tickcli",
    "tickcli [reset]:\r\n Show tick/tickless counters and idle ratio window\r\n",
    prvTickCliCommand,
    -1
};

static const CLI_Command_Definition_t xTopCommand =
{
    "top",
    "top start [seconds]|stop:\r\n Show per-task CPU usage periodically\r\n",
    prvTopCommand,
    -1
};

static const CLI_Command_Definition_t xTaskProfCommand =
{
    "taskprof",
    "taskprof [start [seconds]|stop|flush|reset|status]:\r\n Control explicit task top8 profiling capture\r\n",
    prvTaskProfCommand,
    -1
};

static const CLI_Command_Definition_t xHeapStatsCommand =
{
    "heap-stats",
    "heap-stats:\r\n Show FreeRTOS heap usage, fragmentation indicators, and allocation counters\r\n",
    prvHeapStatsCommand,
    0
};

static const CLI_Command_Definition_t xResetCommand =
{
    "reset",
    "reset:\r\n Reboot SoC into download mode\r\n",
    prvResetCommand,
    0
};

static const CLI_Command_Definition_t xRebootCommand =
{
    "reboot",
    "reboot:\r\n Reboot SoC normally\r\n",
    prvRebootCommand,
    0
};

static const CLI_Command_Definition_t xSysMonitorCommand =
{
    "sys-monitor",
    "sys-monitor [enable|disable|status]:\r\n Control CP PS/PHY health monitor\r\n",
    prvSysMonitorCommand,
    -1
};

static const CLI_Command_Definition_t xVtickShowCommand =
{
    "vtickshow",
    "vtickshow:\r\n Show PS, PHY and AP vTickWatch counters\r\n",
    prvVtickShowCommand,
    0
};

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
static const CLI_Command_Definition_t xUsbDiagCommand =
{
    "usb-diag",
    "usb-diag:\r\n Show USB device state and key controller registers\r\n",
    prvUsbDiagCommand,
    0
};
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
static const CLI_Command_Definition_t xCplogModeCommand =
{
    "cplog-mode",
    "cplog-mode [status|simple|cplog]:\r\n Show or switch COM33 VCP mode\r\n",
    prvCplogModeCommand,
    -1
};

static const CLI_Command_Definition_t xCplogDumpCommand =
{
    "cplog-dump",
    "cplog-dump:\r\n Auto replay pending CP assert dump through CPLOG VCP\r\n",
    prvCplogDumpCommand,
    0
};

#endif
#endif

static const CLI_Command_Definition_t xPanicTestCommand =
{
    "panic_test",
    "panic_test [assert|abort|undef|pabort|dabort|bktrace]:\r\n Trigger fatal-path diagnostics or dump a call stack backtrace\r\n",
    prvPanicTestCommand,
    1
};

static void prvCliWriteUart(void *ctx, const char *data, unsigned long len)
{
    unsigned long chunk;
    unsigned long burst_left;

    (void)ctx;

    if ((data == (const char *)0) || (len == 0u) ||
        (io_output_enabled() == 0U))
    {
        return;
    }

    while (len > 0u)
    {
        burst_left = CLI_UART_TX_BURST_SIZE - s_cli_uart_tx_burst_bytes;
        chunk = (len < burst_left) ? len : burst_left;
        bsp_uart_write(data, (int)chunk);

        data += chunk;
        len -= chunk;
        s_cli_uart_tx_burst_bytes += chunk;

        if (s_cli_uart_tx_burst_bytes >= CLI_UART_TX_BURST_SIZE)
        {
            s_cli_uart_tx_burst_bytes = 0u;
            /* Keep long CLI dumps below the host UART receive limit. */
            vTaskDelay(CLI_UART_TX_PAUSE_TICKS);
        }
    }
}

static void prvCliWriteString(const char *str)
{
    if (str == (const char *)0)
    {
        return;
    }

    prvCliWriteUart(NULL, str, (unsigned long)strlen(str));
}

static void prvCliUartRxNotify(void *arg)
{
    TaskHandle_t cli_task = (TaskHandle_t)arg;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    if (cli_task != (TaskHandle_t)0)
    {
        vTaskNotifyGiveFromISR(cli_task, &xHigherPriorityTaskWoken);
    }
}

static const char *prvCliCanonicalizeLine(const char *input, char *scratch, size_t scratch_len)
{
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1) && defined(ENABLE_U560_SLEEP) && (ENABLE_U560_SLEEP == 1)
    return ap_sleep_cli_canonicalize_line(input, scratch, (unsigned long)scratch_len);
#else
    (void)scratch;
    (void)scratch_len;
    return input;
#endif
}

void cli_app_emit_banner(cli_app_write_fn_t write_fn, void *ctx)
{
    static const char s_banner[] = "\r\nFreeRTOS CLI ready. Type 'help'.\r\n";

    if (write_fn == NULL)
    {
        return;
    }

    write_fn(ctx, s_banner, (unsigned long)(sizeof(s_banner) - 1u));
}

void cli_app_emit_prompt(cli_app_write_fn_t write_fn, void *ctx)
{
    static const char s_prompt[] = "cli> ";

    if (write_fn == NULL)
    {
        return;
    }

    write_fn(ctx, s_prompt, (unsigned long)(sizeof(s_prompt) - 1u));
}

void cli_app_write(const char *data, unsigned long len)
{
    if ((s_cli_command_output != NULL) &&
        (xTaskGetCurrentTaskHandle() == s_cli_command_task))
    {
        s_cli_command_write(s_cli_command_ctx, data, len);
    }
}

void cli_app_printf(const char *format, ...)
{
    va_list args;

    if ((s_cli_command_output == NULL) ||
        (xTaskGetCurrentTaskHandle() != s_cli_command_task))
    {
        return;
    }

    va_start(args, format);
    (void)vsnprintf(s_cli_command_output, configCOMMAND_INT_MAX_OUTPUT_SIZE, format, args);
    va_end(args);
    s_cli_command_write(s_cli_command_ctx, s_cli_command_output,
                        (unsigned long)strlen(s_cli_command_output));
    s_cli_command_output[0] = '\0';
}

void cli_app_process_line(cli_app_write_fn_t write_fn, void *ctx, const char *line)
{
    char output[configCOMMAND_INT_MAX_OUTPUT_SIZE];
    char canonical_input[CLI_INPUT_MAX_LEN + 16u];
    const char *resolved_line;
    BaseType_t xMoreData;

    if ((write_fn == NULL) || (line == NULL))
    {
        return;
    }

    resolved_line = prvCliCanonicalizeLine(line, canonical_input, sizeof(canonical_input));
    if ((resolved_line == NULL) || (resolved_line[0] == '\0'))
    {
        return;
    }

    if (s_cli_lock == NULL)
    {
        static const char unavailable[] = "CLI unavailable\r\n";
        write_fn(ctx, unavailable, sizeof(unavailable) - 1U);
        return;
    }
    (void)xSemaphoreTake(s_cli_lock, portMAX_DELAY);

    s_cli_command_write = write_fn;
    s_cli_command_ctx = ctx;
    s_cli_command_task = xTaskGetCurrentTaskHandle();
    s_cli_command_output = output;

    do
    {
        output[0] = '\0';
        xMoreData = FreeRTOS_CLIProcessCommand(resolved_line, output, sizeof(output));
        if (output[0] != '\0')
        {
            write_fn(ctx, output, (unsigned long)strlen(output));
        }
    } while (xMoreData != pdFALSE);

    s_cli_command_output = NULL;
    s_cli_command_task = NULL;
    s_cli_command_write = NULL;
    s_cli_command_ctx = NULL;

    (void)xSemaphoreGive(s_cli_lock);
}

static BaseType_t prvTaskStatsCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    TaskStatus_t *task_status;
    task_stats_entry_t *task;
    UBaseType_t task_capacity;
    UBaseType_t i;
    char state;

    (void)pcCommandString;

    if ((pcWriteBuffer == NULL) || (xWriteBufferLen == 0u))
    {
        return pdFALSE;
    }

    if (s_task_stats_tasks == NULL)
    {
        task_capacity = uxTaskGetNumberOfTasks() + 4u;
        s_task_stats_tasks = pvPortMalloc(task_capacity * sizeof(*s_task_stats_tasks));
        task_status = pvPortMalloc(task_capacity * sizeof(*task_status));
        if ((s_task_stats_tasks == NULL) || (task_status == NULL))
        {
            vPortFree(s_task_stats_tasks);
            vPortFree(task_status);
            s_task_stats_tasks = NULL;
            (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                           "task-stats: no memory\r\n");
            return pdFALSE;
        }

        vTaskSuspendAll();
        s_task_stats_count = uxTaskGetSystemState(task_status,
                                                   task_capacity, NULL);
        for (i = 0u; i < s_task_stats_count; i++)
        {
            (void)strncpy(s_task_stats_tasks[i].name,
                          task_status[i].pcTaskName,
                          sizeof(s_task_stats_tasks[i].name) - 1u);
            s_task_stats_tasks[i].name[sizeof(s_task_stats_tasks[i].name) - 1u] = '\0';
            s_task_stats_tasks[i].handle = task_status[i].xHandle;
            s_task_stats_tasks[i].state = task_status[i].eCurrentState;
            s_task_stats_tasks[i].priority = task_status[i].uxCurrentPriority;
            s_task_stats_tasks[i].stack_high_water_mark = task_status[i].usStackHighWaterMark;
            s_task_stats_tasks[i].task_number = task_status[i].xTaskNumber;
        }
        (void)xTaskResumeAll();
        vPortFree(task_status);
        s_task_stats_index = 0u;
        if (s_task_stats_count == 0u)
        {
            vPortFree(s_task_stats_tasks);
            s_task_stats_tasks = NULL;
            (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                           "task-stats: snapshot failed\r\n");
            return pdFALSE;
        }

        (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                       "Name            State  Handle      Prio  Stack  Num\r\n");
        return pdTRUE;
    }

    task = &s_task_stats_tasks[s_task_stats_index];
    switch (task->state)
    {
        case eRunning:
            state = 'X';
            break;
        case eReady:
            state = 'R';
            break;
        case eBlocked:
            state = 'B';
            break;
        case eSuspended:
            state = 'S';
            break;
        case eDeleted:
            state = 'D';
            break;
        case eInvalid:
        default:
            state = '?';
            break;
    }

    (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                   "%-15s\t%c\t0x%08lx\t%u\t%u\t%u\r\n",
                   task->name, state,
                   (unsigned long)(uintptr_t)task->handle,
                   (unsigned int)task->priority,
                   (unsigned int)task->stack_high_water_mark,
                   (unsigned int)task->task_number);

    s_task_stats_index++;
    if (s_task_stats_index < s_task_stats_count)
    {
        return pdTRUE;
    }

    vPortFree(s_task_stats_tasks);
    s_task_stats_tasks = NULL;
    s_task_stats_count = 0u;
    s_task_stats_index = 0u;
    return pdFALSE;
}

static BaseType_t prvUptimeCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    (void)pcCommandString;
    (void)snprintf(pcWriteBuffer, xWriteBufferLen, "ticks=%lu\r\n", (unsigned long)xTaskGetTickCount());
    return pdFALSE;
}

static BaseType_t prvVersionCommand( char * pcWriteBuffer, size_t xWriteBufferLen, const char * pcCommandString )
{
    const char * pcCpVersion = "unknown";

    ( void ) pcCommandString;
#if ENABLE_U560_CONTROL_PLANE
    static const char pcPrefix[] = "+CPVERSION:";
    char pcReply[ 256 ];

    if( u560_at_command( "AT+CPVERSION?", 3000U, pcReply, sizeof( pcReply ) ) == 0 )
    {
        char * pcContext = NULL;
        const char * pcValue = NULL;

        for( char * pcLine = strtok_r( pcReply, "\r\n", &pcContext );
             pcLine != NULL; pcLine = strtok_r( NULL, "\r\n", &pcContext ) )
        {
            if( strncmp( pcLine, pcPrefix, sizeof( pcPrefix ) - 1U ) == 0 )
            {
                pcValue = pcLine + sizeof( pcPrefix ) - 1U;
                pcValue += strspn( pcValue, " \t" );
            }
            else if( strcmp( pcLine, "OK" ) == 0 && pcValue != NULL && *pcValue != '\0' )
            {
                pcCpVersion = pcValue;
                break;
            }
        }
    }
#endif
    ( void ) snprintf( pcWriteBuffer, xWriteBufferLen, "%s\r\nCP: version=%s\r\n",
                       ap_version_banner(), pcCpVersion );
    return pdFALSE;
}

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
static const char *prvUsbVcpStateName(uint32_t state)
{
    switch (state)
    {
        case VCP_STATE_OPEN:
            return "open";
        case VCP_STATE_CLOSE:
            return "close";
        default:
            return "unknown";
    }
}

static const char *prvUsbProfileName(int profile)
{
    switch (profile)
    {
        case U560_USB_PROFILE_VCP:
            return "vcp";
        case U560_USB_PROFILE_RNDIS_ONLY:
            return "rndis";
        case U560_USB_PROFILE_FULL:
            return "full";
        default:
            return "unknown";
    }
}

static const char *prvUsbModeName(usb_device_mode_t mode)
{
    switch (mode)
    {
        case USB_DEVICE_MODE_RUNTIME:
            return "runtime";
        case USB_DEVICE_MODE_DOWNLOAD:
            return "download";
        default:
            return "unknown";
    }
}

static const char *prvUsbSpeedName(uint32_t speed)
{
    switch (speed)
    {
        case USB_SPEED_LOW:
            return "low";
        case USB_SPEED_FULL:
            return "full";
        case USB_SPEED_HIGH:
            return "high";
        case USB_SPEED_SUPER:
            return "super";
        case USB_SPEED_SUPER_PLUS:
            return "super+";
        default:
            return "unknown";
    }
}

static const char *prvUsbDeviceStateName(uint32_t state)
{
    switch (state)
    {
        case USB_STATE_ATTACHED:
            return "attached";
        case USB_STATE_POWERED:
            return "powered";
        case USB_STATE_DEFAULT:
            return "default";
        case USB_STATE_ADDRESS:
            return "address";
        case USB_STATE_CONFIGURED:
            return "configured";
        case USB_STATE_SUSPENDED:
            return "suspended";
        default:
            return "unknown";
    }
}

static const char *prvUsbEp0StateName(uint32_t state)
{
    switch (state)
    {
        case USB_CTL_IDLE:
            return "idle";
        case USB_CTL_DATA_IN:
            return "data_in";
        case USB_CTL_LAST_DATA_IN:
            return "last_in";
        case USB_CTL_DATA_OUT:
            return "data_out";
        case USB_CTL_LAST_DATA_OUT:
            return "last_out";
        case USB_CTL_STATUS_IN:
            return "status_in";
        case USB_CTL_STATUS_OUT:
            return "status_out";
        default:
            return "unknown";
    }
}

static const char *prvUsbResetStateName(uint32_t state)
{
    switch (state)
    {
        case RST_START_REQ:
            return "start_req";
        case RST_START_DONE:
            return "start_done";
        case RST_DISCONNET:
            return "disconnect";
        case RST_RECONNET:
            return "reconnect_t";
        case RST_RECONDONE:
            return "reconnect_ok";
        case RST_USB_RECONNECT:
            return "usb_reconnect";
        case RST_USB_RECONNECT_DONE:
            return "usb_recon_ok";
        case RST_USB_PLUG:
            return "usb_plug";
        case RST_USB_UNPLUG:
            return "usb_unplug";
        case RST_USB_SET_ADRESS:
            return "set_addr";
        case RST_USB_SET_PWRDNE:
            return "set_pwrdne";
        case RST_USB_BY_HOST:
            return "host_reset";
        default:
            return "unknown";
    }
}

static const char *prvUsbOsName(uint32_t os)
{
    switch (os)
    {
        case USBD_OS_WIN:
            return "win";
        case USBD_OS_LINUX:
            return "linux";
        default:
            return "unknown";
    }
}

#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
static const char *prvTraceVcpOwnerName(u560_trace_vcp_owner_t owner)
{
    switch (owner)
    {
        case U560_TRACE_VCP_OWNER_NONE:
            return "none";
        case U560_TRACE_VCP_OWNER_CPLOG:
            return "cplog";
        case U560_TRACE_VCP_OWNER_SIMPLECLI:
            return "simplecli";
        default:
            return "unknown";
    }
}

static BaseType_t prvCplogModeCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    u560_usb_trace_vcp_mode_t old_mode;
    u560_usb_trace_vcp_mode_t new_mode;
    int set_ret = 0;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    old_mode = u560_usb_trace_vcp_mode_get();
    new_mode = old_mode;

    if ((parameter == NULL) || (parameter_len == 0) ||
        prvCliParameterEquals(parameter, parameter_len, "status"))
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cplog-mode: mode=%s vcp=%s owner=%s\r\n",
                       u560_usb_trace_vcp_mode_name(old_mode),
                       prvUsbVcpStateName((uint32_t)UsbHandleInfo.xUsbLogVCPState),
                       prvTraceVcpOwnerName(u560_usb_trace_get_owner()));
        return pdFALSE;
    }

    if (prvCliParameterEquals(parameter, parameter_len, "simple"))
    {
        new_mode = U560_USB_TRACE_VCP_MODE_SIMPLE;
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "cplog") ||
             prvCliParameterEquals(parameter, parameter_len, "trace"))
    {
        new_mode = U560_USB_TRACE_VCP_MODE_CPLOG;
    }
    else
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: cplog-mode [status|simple|cplog]\r\n");
        return pdFALSE;
    }

    if (new_mode != old_mode)
    {
        set_ret = u560_usb_trace_vcp_mode_set(new_mode);
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "cplog-mode: %s -> %s ret=%d\r\n",
                   u560_usb_trace_vcp_mode_name(old_mode),
                   u560_usb_trace_vcp_mode_name(u560_usb_trace_vcp_mode_get()),
                   set_ret);
    return pdFALSE;
}

static BaseType_t prvCplogDumpCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    u560_cplog_trace_relay_diag_t diag;
    const char *path = "auto";
    int force = 0;
    int ret;

    (void)pcCommandString;

    if (u560_cplog_trace_relay_get_diag(&diag) != 0)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "cplog-dump: path=unavailable ret=-1\r\n");
        return pdFALSE;
    }

    if (diag.dump_notify_valid == 0u)
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cplog-dump: path=auto_no_notify notify=0 seq=%lu last=%lu\r\n",
                       (unsigned long)diag.dump_notify_seq,
                       (unsigned long)diag.dump_last_seq);
        return pdFALSE;
    }

    if (u560_usb_trace_vcp_mode_get() != U560_USB_TRACE_VCP_MODE_CPLOG)
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cplog-dump: path=auto_wrong_mode mode=%s vcp=%s\r\n",
                       u560_usb_trace_vcp_mode_name(u560_usb_trace_vcp_mode_get()),
                       prvUsbVcpStateName((uint32_t)UsbHandleInfo.xUsbLogVCPState));
        return pdFALSE;
    }

    if (UsbHandleInfo.xUsbLogVCPState != VCP_STATE_OPEN)
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cplog-dump: path=auto_wait_log_tool vcp=%s notify=1 seq=%lu\r\n",
                       prvUsbVcpStateName((uint32_t)UsbHandleInfo.xUsbLogVCPState),
                       (unsigned long)diag.dump_notify_seq);
        return pdFALSE;
    }

    force = (diag.dump_notify_seq == diag.dump_last_seq) ? 1 : 0;
    path = (force != 0) ? "auto_force" : "auto_run";

    ret = u560_cplog_trace_relay_request_dump_replay();
    if (ret == 0)
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cplog-dump: path=%s ret=0 force=%d seq=%lu last=%lu\r\n",
                       path,
                       force,
                       (unsigned long)diag.dump_notify_seq,
                       (unsigned long)diag.dump_last_seq);
    }
    else if (ret == -2)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "cplog-dump: path=%s_no_notify ret=-2\r\n", path);
    }
    else if (ret == -3)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "cplog-dump: path=%s_wait_log_tool ret=-3\r\n", path);
    }
    else if (ret == -4)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "cplog-dump: path=%s_wrong_mode ret=-4\r\n", path);
    }
    else if (ret == -5)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "cplog-dump: path=%s_busy ret=-5\r\n", path);
    }
    else
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "cplog-dump: path=%s_failed ret=%d\r\n", path, ret);
    }

    return pdFALSE;
}

#endif
#endif

static BaseType_t prvClockDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    bsp_uart_diag_t uart_diag;
    u560_tick_diag_t tick_diag;

    (void)pcCommandString;

    bsp_uart_get_diag(&uart_diag);
    u560_tick_get_diag(&tick_diag);

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "uart: init=%s base=0x%08lx clk=%lu baud=%lu divisor=%lu lcr=0x%02lx lsr=0x%02lx ier=0x%02lx iir=0x%02lx irq=%lu rxirq=%lu rxnotify=%lu rxen=%s\r\n"
                   "tick: cfg=%s cntfrq=%lu fallback=%lu tick_hz=%lu reload=%lu irq=%lu prio=0x%02lx ctl=0x%lx\r\n",
                   uart_diag.initialized ? "yes" : "no",
                   (unsigned long)uart_diag.base,
                   (unsigned long)uart_diag.clock_hz,
                   (unsigned long)uart_diag.baudrate,
                   (unsigned long)uart_diag.divisor,
                   (unsigned long)uart_diag.lcr,
                   (unsigned long)uart_diag.lsr,
                   (unsigned long)uart_diag.ier,
                   (unsigned long)uart_diag.iir,
                   (unsigned long)uart_diag.irq_id,
                   (unsigned long)uart_diag.rx_irq_count,
                   (unsigned long)uart_diag.rx_notify_count,
                   uart_diag.rx_irq_enabled ? "yes" : "no",
                   tick_diag.configured ? "yes" : "no",
                   (unsigned long)tick_diag.counter_freq_hz,
                   (unsigned long)tick_diag.fallback_freq_hz,
                   (unsigned long)tick_diag.tick_rate_hz,
                   (unsigned long)tick_diag.reload_count,
                   (unsigned long)tick_diag.gic_id,
                   (unsigned long)tick_diag.priority,
                   (unsigned long)tick_diag.control);
    return pdFALSE;
}

static BaseType_t prvVirtioDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    virtio_net_device *dev;
    u560_5gnet_diag_t net_diag;
    virtio_transport_profile_snapshot transport_snapshot;
    virtio_net_profile_snapshot net_snapshot;
    virtqueue_profile_snapshot rxq_snapshot;
    virtqueue_profile_snapshot txq_snapshot;
    uni_netbuf_pool_stats_snapshot main_stats;
    uni_netbuf_pool_stats_snapshot normal_stats;
    uni_netbuf_debug_stats_snapshot netbuf_dbg;

    (void)pcCommandString;

    dev = u560_5gnet_get_device();
    if (dev == NULL)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "virtio: 5gnet device not ready\r\n");
        return pdFALSE;
    }

    memset(&net_snapshot, 0, sizeof(net_snapshot));
    memset(&net_diag, 0, sizeof(net_diag));
    memset(&transport_snapshot, 0, sizeof(transport_snapshot));
    memset(&rxq_snapshot, 0, sizeof(rxq_snapshot));
    memset(&txq_snapshot, 0, sizeof(txq_snapshot));
    memset(&main_stats, 0, sizeof(main_stats));
    memset(&normal_stats, 0, sizeof(normal_stats));
    memset(&netbuf_dbg, 0, sizeof(netbuf_dbg));

    u560_5gnet_get_diag(&net_diag);
    virtio_transport_get_profile_snapshot(&dev->transport, &transport_snapshot);
    virtio_net_get_profile_snapshot(dev, &net_snapshot);
    virtqueue_get_profile_snapshot(&dev->rx_queue, &rxq_snapshot);
    virtqueue_get_profile_snapshot(&dev->tx_queue, &txq_snapshot);
    uni_netbuf_get_pool_stats(&main_stats, &normal_stats);
    uni_netbuf_get_debug_stats(&netbuf_dbg);

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "5gnet: irq=%lu vring=%lu config=%lu cpassert=%lu last=0x%08lx\r\n"
                   "virq: ack=%lu last=0x%08lx ap2cp=%lu cp2ap=%lu reclaim=%lu/%lu\r\n"
                   "virtio: tx=%lu rx=%lu tx_err=%lu rx_err=%lu last_tx=%lu last_rx=%lu\r\n"
                   "rxq: free_head=%lu num_free=%lu add_buf=%lu push=%lu get_buf=%lu kick=%lu\r\n"
                   "txq: free_head=%lu num_free=%lu add_buf=%lu add_chain=%lu push=%lu get_buf=%lu kick=%lu used=%u last_used=%u seen=%u pend=%lu\r\n"
                   "uni-transit: total=%lu free=%lu low=%lu alloc=%lu free_ops=%lu fail=%lu\r\n"
                   "uni-normal: total=%lu free=%lu low=%lu alloc=%lu free_ops=%lu fail=%lu\r\n"
                   "netbuf-route: prefer_normal=%lu hit=%lu fb_main=%lu normal_spare=%lu direct_main=%lu normal_only=%lu/%lu fail=%lu\r\n"
                   "netbuf-cache: clean=%lu/%luB inval=%lu/%luB cleaninv=%lu/%luB\r\n"
                   "netbuf-copy: memcpy=%lu/%luB tx_fb=%lu/%luB rx_fb=%lu/%luB\r\n",
                   (unsigned long)net_diag.irq_count,
                   (unsigned long)net_diag.vring_irq_count,
                   (unsigned long)net_diag.config_irq_count,
                   (unsigned long)net_diag.cpassert_seen,
                   (unsigned long)net_diag.last_pending_mask,
                   (unsigned long)transport_snapshot.profile.ack_interrupt_count,
                   (unsigned long)transport_snapshot.profile.last_irq_status,
                   (unsigned long)transport_snapshot.profile.last_ap2cp_int_count,
                   (unsigned long)transport_snapshot.profile.last_cp2ap_int_count,
                   (unsigned long)net_snapshot.profile.tx_reclaim_runs,
                   (unsigned long)net_snapshot.profile.tx_reclaim_descs,
                   (unsigned long)net_snapshot.tx_packets,
                   (unsigned long)net_snapshot.rx_packets,
                   (unsigned long)net_snapshot.tx_errors,
                   (unsigned long)net_snapshot.rx_errors,
                   (unsigned long)net_snapshot.profile.last_tx_len,
                   (unsigned long)net_snapshot.profile.last_rx_len,
                   (unsigned long)rxq_snapshot.free_head,
                   (unsigned long)rxq_snapshot.num_free,
                   (unsigned long)rxq_snapshot.add_buf_count,
                   (unsigned long)rxq_snapshot.push_avail_count,
                   (unsigned long)rxq_snapshot.get_buf_count,
                   (unsigned long)rxq_snapshot.kick_count,
                   (unsigned long)txq_snapshot.free_head,
                   (unsigned long)txq_snapshot.num_free,
                   (unsigned long)txq_snapshot.add_buf_count,
                   (unsigned long)txq_snapshot.add_chain_count,
                   (unsigned long)txq_snapshot.push_avail_count,
                   (unsigned long)txq_snapshot.get_buf_count,
                   (unsigned long)txq_snapshot.kick_count,
                   (unsigned int)txq_snapshot.used_idx,
                   (unsigned int)txq_snapshot.last_used_idx,
                   (unsigned int)txq_snapshot.last_seen_used_idx,
                   (unsigned long)txq_snapshot.used_pending,
                   (unsigned long)main_stats.total,
                   (unsigned long)main_stats.free_count,
                   (unsigned long)main_stats.low_watermark,
                   (unsigned long)main_stats.alloc_count,
                   (unsigned long)main_stats.free_ops,
                   (unsigned long)main_stats.alloc_fail_count,
                   (unsigned long)normal_stats.total,
                   (unsigned long)normal_stats.free_count,
                   (unsigned long)normal_stats.low_watermark,
                   (unsigned long)normal_stats.alloc_count,
                   (unsigned long)normal_stats.free_ops,
                   (unsigned long)normal_stats.alloc_fail_count,
                   (unsigned long)netbuf_dbg.prefer_normal_requests,
                   (unsigned long)netbuf_dbg.prefer_normal_hits,
                   (unsigned long)netbuf_dbg.prefer_normal_fallback_main,
                   (unsigned long)netbuf_dbg.normal_spare_hits,
                   (unsigned long)netbuf_dbg.direct_main_hits,
                   (unsigned long)netbuf_dbg.normal_only_requests,
                   (unsigned long)netbuf_dbg.normal_only_hits,
                   (unsigned long)netbuf_dbg.normal_only_fail,
                   (unsigned long)netbuf_dbg.cache_clean_ops,
                   (unsigned long)netbuf_dbg.cache_clean_bytes,
                   (unsigned long)netbuf_dbg.cache_invalidate_ops,
                   (unsigned long)netbuf_dbg.cache_invalidate_bytes,
                   (unsigned long)netbuf_dbg.cache_clean_invalidate_ops,
                   (unsigned long)netbuf_dbg.cache_clean_invalidate_bytes,
                   (unsigned long)netbuf_dbg.memcpy_ops,
                   (unsigned long)netbuf_dbg.memcpy_bytes,
                   (unsigned long)netbuf_dbg.tx_fallback_copy_ops,
                   (unsigned long)netbuf_dbg.tx_fallback_copy_bytes,
                   (unsigned long)netbuf_dbg.rx_fallback_copy_ops,
                   (unsigned long)netbuf_dbg.rx_fallback_copy_bytes);
    return pdFALSE;
}

static BaseType_t prvCpIdleTxCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    BaseType_t param_len = 0;
    const char *param;
    int clear = 0;

    param = FreeRTOS_CLIGetParameter(pcCommandString, 1, &param_len);
    if ((param != NULL) && (param_len == 5) && (strncmp(param, "clear", 5U) == 0))
    {
        clear = 1;
    }
    else if (param != NULL)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "usage: cp-idle-tx [clear]\r\n");
        return pdFALSE;
    }

    (void)u560_cp_idle_tx_diag_format(pcWriteBuffer, xWriteBufferLen, clear);
    return pdFALSE;
}

static BaseType_t prvFastNatDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    u560_fast_nat_stats_snapshot stats;
    const char *parameter;
    BaseType_t parameter_len = 0;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (prvCliParameterEquals(parameter, parameter_len, "reset"))
    {
        u560_fast_nat_reset_stats();
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "fastnat: counters reset\r\n");
        return pdFALSE;
    }

    if (prvCliParameterEquals(parameter, parameter_len, "enable") ||
        prvCliParameterEquals(parameter, parameter_len, "on"))
    {
        u560_fast_nat_set_enabled(1);
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "disable") ||
             prvCliParameterEquals(parameter, parameter_len, "off"))
    {
        u560_fast_nat_set_enabled(0);
    }

    memset(&stats, 0, sizeof(stats));
    u560_fast_nat_get_stats(&stats);
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "fastnat: mode=%s rx=%lu disabled=%lu in=%lu/%lu out=%lu/%lu hit=%lu dry=%lu fwd=%lu fb=%lu miss=%lu\r\n"
                   "fastnat-drop: short=%lu non_ipv4=%lu frag=%lu proto=%lu ack=%lu ctrl=%lu ttl=%lu unknown=%lu no_wan=%lu no_lan=%lu\r\n"
                   "fastnat-tx: mac_miss=%lu alloc_fail=%lu csum_fail=%lu tx_fail=%lu\r\n",
                   u560_fast_nat_is_enabled() ? "on" : "off",
                   (unsigned long)stats.rx_packets,
                   (unsigned long)stats.disabled,
                   (unsigned long)stats.inbound_hit,
                   (unsigned long)stats.inbound_miss,
                   (unsigned long)stats.outbound_hit,
                   (unsigned long)stats.outbound_miss,
                   (unsigned long)stats.lookup_hit,
                   (unsigned long)stats.dry_run_hit,
                   (unsigned long)stats.forwarded,
                   (unsigned long)stats.fallback,
                   (unsigned long)stats.lookup_miss,
                   (unsigned long)stats.short_frame,
                   (unsigned long)stats.non_ipv4,
                   (unsigned long)stats.fragmented,
                   (unsigned long)stats.unsupported_proto,
                   (unsigned long)stats.pure_ack,
                   (unsigned long)stats.tcp_control,
                   (unsigned long)stats.ttl_drop,
                   (unsigned long)stats.unknown_dir,
                   (unsigned long)stats.no_wan_netif,
                   (unsigned long)stats.no_lan_netif,
                   (unsigned long)stats.mac_miss,
                   (unsigned long)stats.alloc_fail,
                   (unsigned long)stats.checksum_fail,
                   (unsigned long)stats.tx_fail);
    return pdFALSE;
}

static BaseType_t prvTickCliCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    u560_tick_diag_t tick_diag;
    uint32_t sleep_ratio_permille = 0u;
    uint32_t idle_ratio_permille = 0u;
    uint32_t elapsed_ms = 0u;
    uint32_t window_ms = 0u;
    uint32_t light_ratio_permille = 0u;
    uint64_t light_ms = 0u;
    uint64_t elapsed_ms_64 = 0u;
    uint64_t window_ms_64 = 0u;
    const char *tickless_build_state = (configUSE_TICKLESS_IDLE != 0) ? "on" : "off";
    const char *tickless_runtime_state;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (prvCliParameterEquals(parameter, parameter_len, "reset")) {
        u560_tick_diag_reset();
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "tickcli: counters reset\r\n");
        return pdFALSE;
    }

    memset(&tick_diag, 0, sizeof(tick_diag));
    u560_tick_get_diag(&tick_diag);
    tickless_runtime_state = tick_diag.tickless_runtime_enabled ? "on" : "off";

    if (tick_diag.counter_freq_hz != 0u) {
        light_ms = (tick_diag.light_sleep_counts * 1000ULL) / tick_diag.counter_freq_hz;
        elapsed_ms_64 = (tick_diag.tickless_elapsed_counts * 1000ULL) / (uint64_t)tick_diag.counter_freq_hz;
        window_ms_64 = (tick_diag.tickless_window_counts * 1000ULL) / (uint64_t)tick_diag.counter_freq_hz;
        if (elapsed_ms_64 > 0xFFFFFFFFu) {
            elapsed_ms = 0xFFFFFFFFu;
        } else {
            elapsed_ms = (uint32_t)elapsed_ms_64;
        }
        if (window_ms_64 > 0xFFFFFFFFu) {
            window_ms = 0xFFFFFFFFu;
        } else {
            window_ms = (uint32_t)window_ms_64;
        }
    }
    if (tick_diag.tickless_expected_counts != 0ULL) {
        sleep_ratio_permille = (uint32_t)((tick_diag.tickless_elapsed_counts * 1000ULL) / tick_diag.tickless_expected_counts);
    }
    if (tick_diag.tickless_window_counts != 0ULL) {
        light_ratio_permille = (uint32_t)((tick_diag.light_sleep_counts * 1000ULL) / tick_diag.tickless_window_counts);
        idle_ratio_permille = (uint32_t)((tick_diag.tickless_elapsed_counts * 1000ULL) / tick_diag.tickless_window_counts);
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "tickcli: cfg=%s build=%s runtime=%s reload=%lu cntfrq=%lu ctl=0x%lx irq=%lu prio=0x%02lx\r\n"
                   "tickcli: attempts=%lu complete=%lu deep=%lu deep_fail=%lu idle_abort=%lu exp_ticks=%lu slept_ticks=%lu\r\n"
                   "tickcli: window_ms=%lu idle_ms=%lu idle_ratio=%lu.%01lu%% sleep_hit=%lu.%01lu%%\r\n"
                   "tickcli: light_entries=%lu light_ms=%lu light_ratio=%lu.%01lu%%\r\n",
                   tick_diag.configured ? "yes" : "no",
                   tickless_build_state,
                   tickless_runtime_state,
                   (unsigned long)tick_diag.reload_count,
                   (unsigned long)tick_diag.counter_freq_hz,
                   (unsigned long)tick_diag.control,
                   (unsigned long)tick_diag.gic_id,
                   (unsigned long)tick_diag.priority,
                   (unsigned long)tick_diag.tickless_attempts,
                   (unsigned long)tick_diag.tickless_complete_sleeps,
                   (unsigned long)tick_diag.tickless_deep_sleeps,
                   (unsigned long)tick_diag.tickless_abort_sleeps,
                   (unsigned long)tick_diag.tickless_idle_aborts,
                   (unsigned long)tick_diag.tickless_expected_ticks,
                   (unsigned long)tick_diag.tickless_elapsed_ticks,
                   (unsigned long)window_ms,
                   (unsigned long)elapsed_ms,
                   (unsigned long)(idle_ratio_permille / 10u),
                   (unsigned long)(idle_ratio_permille % 10u),
                   (unsigned long)(sleep_ratio_permille / 10u),
                   (unsigned long)(sleep_ratio_permille % 10u),
                   (unsigned long)tick_diag.light_sleep_entries,
                   (unsigned long)((light_ms > 0xffffffffu) ? 0xffffffffu : light_ms),
                   (unsigned long)(light_ratio_permille / 10u),
                   (unsigned long)(light_ratio_permille % 10u));
    return pdFALSE;
}

static BaseType_t prvTopCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    const char *period_parameter;
    BaseType_t parameter_len = 0;
    BaseType_t period_parameter_len = 0;
    unsigned long period_seconds = TOP_DEFAULT_PERIOD_MS / 1000UL;
    char period_buf[16];

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (prvCliParameterEquals(parameter, parameter_len, "stop"))
    {
        s_top_enabled = 0U;
        if (s_top_task_handle != NULL)
        {
            (void)xTaskNotifyGive(s_top_task_handle);
        }
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "top: stopped\r\n");
        return pdFALSE;
    }

    if (!prvCliParameterEquals(parameter, parameter_len, "start"))
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: top start [seconds]|stop\r\n");
        return pdFALSE;
    }

    period_parameter = FreeRTOS_CLIGetParameter(pcCommandString, 2, &period_parameter_len);
    if ((period_parameter != NULL) && (period_parameter_len > 0))
    {
        size_t copy_len = (size_t)period_parameter_len;

        if (copy_len >= sizeof(period_buf))
        {
            copy_len = sizeof(period_buf) - 1U;
        }
        memcpy(period_buf, period_parameter, copy_len);
        period_buf[copy_len] = '\0';
        period_seconds = strtoul(period_buf, NULL, 10);
        if ((period_seconds == 0UL) || (period_seconds > (0xFFFFFFFFUL / 1000UL)))
        {
            (void)snprintf(pcWriteBuffer,
                           xWriteBufferLen,
                           "usage: top start [seconds], seconds must be 1..4294967\r\n");
            return pdFALSE;
        }
    }

    if (s_top_task_handle != NULL)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "top: already running\r\n");
        return pdFALSE;
    }

    s_top_period_ms = (uint32_t)(period_seconds * 1000UL);
    s_top_enabled = 1U;
    if (xTaskCreate(prvTopTask,
                    "top",
                    TOP_TASK_STACK_DEPTH,
                    NULL,
                    TOP_TASK_PRIORITY,
                    &s_top_task_handle) != pdPASS)
    {
        s_top_enabled = 0U;
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "top: task create failed\r\n");
        return pdFALSE;
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "top: started, interval=%lus\r\n",
                   period_seconds);
    return pdFALSE;
}

static void prvTopTask(void *pvParameters)
{
    UBaseType_t task_count;
    UBaseType_t prev_task_count;
    UBaseType_t i;
    uint32_t total_runtime;
    uint32_t prev_total_runtime;
    TaskHandle_t idle_task;

    (void)pvParameters;
    idle_task = xTaskGetIdleTaskHandle();
    prev_task_count = uxTaskGetSystemState(s_top_prev_tasks,
                                           TOP_MAX_TASKS,
                                           &prev_total_runtime);

    while (s_top_enabled != 0U)
    {
        uint32_t total_delta;
        TickType_t delay_ticks;

        delay_ticks = pdMS_TO_TICKS(s_top_period_ms);
        if (delay_ticks == 0U)
        {
            delay_ticks = 1U;
        }
        (void)ulTaskNotifyTake(pdTRUE, delay_ticks);
        if (s_top_enabled == 0U)
        {
            break;
        }

        task_count = uxTaskGetSystemState(s_top_curr_tasks,
                                           TOP_MAX_TASKS,
                                           &total_runtime);
        total_delta = total_runtime - prev_total_runtime;
        if ((task_count == 0U) || (total_delta == 0U))
        {
            prev_task_count = task_count;
            prev_total_runtime = total_runtime;
            continue;
        }

        if (s_cli_lock != NULL)
        {
            (void)xSemaphoreTake(s_cli_lock, portMAX_DELAY);
        }

        prvCliWriteString("\r\ntop: Task             CPU%\r\n");
        for (i = 0U; i < task_count; i++)
        {
            UBaseType_t j;
            uint32_t task_delta = 0U;
            uint32_t cpu_permille;
            char line[64];

            for (j = 0U; j < prev_task_count; j++)
            {
                if (s_top_curr_tasks[i].xHandle == s_top_prev_tasks[j].xHandle)
                {
                    task_delta = s_top_curr_tasks[i].ulRunTimeCounter -
                                 s_top_prev_tasks[j].ulRunTimeCounter;
                    break;
                }
            }

            cpu_permille = (uint32_t)(((uint64_t)task_delta * 1000ULL) / total_delta);
            (void)snprintf(line,
                           sizeof(line),
                           "     %-16s %3lu.%01lu%%%s\r\n",
                           s_top_curr_tasks[i].pcTaskName,
                           (unsigned long)(cpu_permille / 10U),
                           (unsigned long)(cpu_permille % 10U),
                           (s_top_curr_tasks[i].xHandle == idle_task) ? " idle" : "");
            prvCliWriteString(line);
        }

        if (s_cli_lock != NULL)
        {
            (void)xSemaphoreGive(s_cli_lock);
        }

        memcpy(s_top_prev_tasks, s_top_curr_tasks, task_count * sizeof(TaskStatus_t));
        prev_task_count = task_count;
        prev_total_runtime = total_runtime;
    }

    s_top_enabled = 0U;
    s_top_task_handle = NULL;
    vTaskDelete(NULL);
}

static BaseType_t prvVtickShowCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    volatile vTickWatchShare *watchShare = chip_get_vtickwatch_share();

    (void)pcCommandString;
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "vtickshow: ps=%lu rtc=0x%08lx phy=%lu rtc=0x%08lx ap=%lu rtc=0x%08lx\r\n",
                   (unsigned long)watchShare->ps.watchTickCnt,
                   (unsigned long)watchShare->ps.lastRtcCnt,
                   (unsigned long)watchShare->phy.watchTickCnt,
                   (unsigned long)watchShare->phy.lastRtcCnt,
                   (unsigned long)watchShare->ap.watchTickCnt,
                   (unsigned long)watchShare->ap.lastRtcCnt);
    return pdFALSE;
}

static BaseType_t prvTaskProfCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
#if !defined(ENABLE_U560_USB) || (ENABLE_U560_USB != 1)
    (void)pcCommandString;
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "taskprof: unavailable when U560_ENABLE_USB=OFF\r\n");
    return pdFALSE;
#else
    const char *parameter;
    const char *parameter2;
    BaseType_t parameter_len = 0;
    BaseType_t parameter2_len = 0;
    u560_task_profile_diag_diag_t diag;
    unsigned long seconds = 0UL;
    char numbuf[16];

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (prvCliParameterEquals(parameter, parameter_len, "start") ||
        prvCliParameterEquals(parameter, parameter_len, "on") ||
        prvCliParameterEquals(parameter, parameter_len, "enable"))
    {
        parameter2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &parameter2_len);
        if ((parameter2 != NULL) && (parameter2_len > 0))
        {
            size_t copy_len = (size_t)parameter2_len;

            if (copy_len >= sizeof(numbuf))
            {
                copy_len = sizeof(numbuf) - 1U;
            }
            memcpy(numbuf, parameter2, copy_len);
            numbuf[copy_len] = '\0';
            seconds = strtoul(numbuf, NULL, 10);
            if (seconds == 0UL)
            {
                (void)snprintf(pcWriteBuffer,
                               xWriteBufferLen,
                               "usage: taskprof start [seconds]\r\n");
                return pdFALSE;
            }
            u560_task_profile_diag_start_for_seconds((uint32_t)seconds);
        }
        else
        {
            u560_task_profile_diag_set_enabled(1);
        }
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "stop") ||
             prvCliParameterEquals(parameter, parameter_len, "off") ||
             prvCliParameterEquals(parameter, parameter_len, "disable"))
    {
        u560_task_profile_diag_set_enabled(0);
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "flush"))
    {
        u560_task_profile_diag_flush();
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "reset"))
    {
        u560_task_profile_diag_reset();
    }
    else if ((parameter != NULL) && (parameter_len > 0))
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: taskprof [start|stop|flush|reset|status]\r\n");
        return pdFALSE;
    }

    memset(&diag, 0, sizeof(diag));
    u560_task_profile_diag_get_diag(&diag);
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "taskprof: mode=%s period=%lums batch=%lu duration=%lus remain=%lus pending=%lu snap=%lu emit=%lu frame=%lu ring_fail=%lu trunc=%lu skip0=%lu last_tasks=%lu last_total=%lu top=%u.%u%%/%s\r\n",
                   diag.enabled ? "on" : "off",
                   (unsigned long)diag.sample_period_ms,
                   (unsigned long)diag.batch_sample_count,
                   (unsigned long)diag.duration_seconds,
                   (unsigned long)diag.remaining_seconds,
                   (unsigned long)diag.pending_batch_samples,
                   (unsigned long)diag.snapshots_taken,
                   (unsigned long)diag.samples_emitted,
                   (unsigned long)diag.batches_emitted,
                   (unsigned long)diag.ring_write_fail,
                   (unsigned long)diag.truncated_snapshots,
                   (unsigned long)diag.skipped_no_runtime_delta,
                   (unsigned long)diag.last_task_count,
                   (unsigned long)diag.last_runtime_total_delta,
                   (unsigned int)(diag.last_top_cpu_permille / 10U),
                   (unsigned int)(diag.last_top_cpu_permille % 10U),
                   diag.last_top_name);
    return pdFALSE;
#endif
}

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
static BaseType_t prvUsbDiagCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    struct Usb_DevData *usb_dev;
    struct dwc2_udc *udc;
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    const char *trace_mode_name;
    const char *trace_owner_name;
#endif

    (void)pcCommandString;

    usb_dev = (struct Usb_DevData *)getUsbDevInstance();
    if ((usb_dev == NULL) || (usb_dev->PrivateData == NULL))
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "usb: instance not initialized\r\n");
        return pdFALSE;
    }

    udc = (struct dwc2_udc *)usb_dev->PrivateData;
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    trace_mode_name = u560_usb_trace_vcp_mode_name(u560_usb_trace_vcp_mode_get());
    trace_owner_name = prvTraceVcpOwnerName(u560_usb_trace_get_owner());

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "usb: profile=%s(%d) mode=%s(%d) rndis=%s irq=%u\r\n"
                   "trc: mode=%s vcp=%s owner=%s\r\n"
                   "dev: speed=%s(%u) state=%s(%u) cfg=%u start=%lu os=%s(%u) reset=%s(%u) ep0=%s(%u)\r\n"
                   "reg: GINTSTS=0x%08lx GINTMSK=0x%08lx DSTS=0x%08lx DCFG=0x%08lx DCTL=0x%08lx\r\n"
                   "ep : DAINT=0x%08lx DAINTMSK=0x%08lx DIEPMSK=0x%08lx DOEPMSK=0x%08lx\r\n",
                   prvUsbProfileName(u560_usb_profile()),
                   u560_usb_profile(),
                   prvUsbModeName(UsbGetDeviceMode()),
                   (int)UsbGetDeviceMode(),
                   u560_usb_profile_uses_rndis() ? "yes" : "no",
                   (unsigned int)USB_DEV_INT_ID,
                   trace_mode_name,
                   prvUsbVcpStateName((uint32_t)UsbHandleInfo.xUsbLogVCPState),
                   trace_owner_name,
                   prvUsbSpeedName(usb_dev->Speed),
                   (unsigned int)usb_dev->Speed,
                   prvUsbDeviceStateName(usb_dev->State),
                   (unsigned int)usb_dev->State,
                   (unsigned int)udc->IsConfigDone,
                   (unsigned long)udc->StartChck,
                   prvUsbOsName(udc->Os),
                   (unsigned int)udc->Os,
                   prvUsbResetStateName(udc->ResetState),
                   (unsigned int)udc->ResetState,
                   prvUsbEp0StateName(udc->Ep0State),
                   (unsigned int)udc->Ep0State,
                   (unsigned long)USB_OTG_GLB->GINTSTS,
                   (unsigned long)USB_OTG_GLB->GINTMSK,
                   (unsigned long)USB_OTG_DEV->DSTS,
                   (unsigned long)USB_OTG_DEV->DCFG,
                   (unsigned long)USB_OTG_DEV->DCTL,
                   (unsigned long)USB_OTG_DEV->DAINT,
                   (unsigned long)USB_OTG_DEV->DAINTMSK,
                   (unsigned long)USB_OTG_DEV->DIEPMSK,
                   (unsigned long)USB_OTG_DEV->DOEPMSK);
#else
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "usb: profile=%s(%d) mode=%s(%d) rndis=%s irq=%u\r\n"
                   "trc: mode=%s vcp=%s\r\n"
                   "dev: speed=%s(%u) state=%s(%u) cfg=%u start=%lu os=%s(%u) reset=%s(%u) ep0=%s(%u)\r\n"
                   "reg: GINTSTS=0x%08lx GINTMSK=0x%08lx DSTS=0x%08lx DCFG=0x%08lx DCTL=0x%08lx\r\n"
                   "ep : DAINT=0x%08lx DAINTMSK=0x%08lx DIEPMSK=0x%08lx DOEPMSK=0x%08lx\r\n",
                   prvUsbProfileName(u560_usb_profile()),
                   u560_usb_profile(),
                   prvUsbModeName(UsbGetDeviceMode()),
                   (int)UsbGetDeviceMode(),
                   u560_usb_profile_uses_rndis() ? "yes" : "no",
                   (unsigned int)USB_DEV_INT_ID,
                   u560_usb_trace_vcp_mode_name(u560_usb_trace_vcp_mode_get()),
                   prvUsbVcpStateName((uint32_t)UsbHandleInfo.xUsbLogVCPState),
                   prvUsbSpeedName(usb_dev->Speed),
                   (unsigned int)usb_dev->Speed,
                   prvUsbDeviceStateName(usb_dev->State),
                   (unsigned int)usb_dev->State,
                   (unsigned int)udc->IsConfigDone,
                   (unsigned long)udc->StartChck,
                   prvUsbOsName(udc->Os),
                   (unsigned int)udc->Os,
                   prvUsbResetStateName(udc->ResetState),
                   (unsigned int)udc->ResetState,
                   prvUsbEp0StateName(udc->Ep0State),
                   (unsigned int)udc->Ep0State,
                   (unsigned long)USB_OTG_GLB->GINTSTS,
                   (unsigned long)USB_OTG_GLB->GINTMSK,
                   (unsigned long)USB_OTG_DEV->DSTS,
                   (unsigned long)USB_OTG_DEV->DCFG,
                   (unsigned long)USB_OTG_DEV->DCTL,
                   (unsigned long)USB_OTG_DEV->DAINT,
                   (unsigned long)USB_OTG_DEV->DAINTMSK,
                   (unsigned long)USB_OTG_DEV->DIEPMSK,
                   (unsigned long)USB_OTG_DEV->DOEPMSK);
#endif
    return pdFALSE;
}
#endif

static BaseType_t prvHeapStatsCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    HeapStats_t stats;

    (void)pcCommandString;

    memset(&stats, 0, sizeof(stats));
    vPortGetHeapStats(&stats);

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "heap: free=%lu min_ever=%lu largest=%lu smallest=%lu free_blocks=%lu\r\n"
                   "heap: allocs=%lu frees=%lu total=%lu used=%lu\r\n",
                   (unsigned long)stats.xAvailableHeapSpaceInBytes,
                   (unsigned long)stats.xMinimumEverFreeBytesRemaining,
                   (unsigned long)stats.xSizeOfLargestFreeBlockInBytes,
                   (unsigned long)stats.xSizeOfSmallestFreeBlockInBytes,
                   (unsigned long)stats.xNumberOfFreeBlocks,
                   (unsigned long)stats.xNumberOfSuccessfulAllocations,
                   (unsigned long)stats.xNumberOfSuccessfulFrees,
                   (unsigned long)configTOTAL_HEAP_SIZE,
                   (unsigned long)(configTOTAL_HEAP_SIZE - stats.xAvailableHeapSpaceInBytes));
    return pdFALSE;
}

static BaseType_t prvResetCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    (void)pcCommandString;

    io_printf("reset to download !\r\n");
    sys_monitor_reset_to_download();

    (void)snprintf(pcWriteBuffer, xWriteBufferLen, "reset returned unexpectedly\r\n");
    return pdFALSE;
}

static BaseType_t prvRebootCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    (void)pcCommandString;

    io_printf("board start reboot\r\n");
    sys_monitor_silent_reboot();

    (void)snprintf(pcWriteBuffer, xWriteBufferLen, "reboot returned unexpectedly\r\n");
    return pdFALSE;
}

static BaseType_t prvSysMonitorCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    sys_monitor_status_t status;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if ((parameter == NULL) || (parameter_len <= 0) ||
        prvCliParameterEquals(parameter, parameter_len, "status"))
    {
        sys_monitor_get_status(&status);
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "sys-monitor: started=%lu enabled=%lu policy=0x%lx ps_magic=%lu ps_stale=%lu "
                       "phy_magic=%lu phy_stale=%lu m3_magic=%lu m3_stale=%lu timeout=0x%lx reboot=%lu\r\n"
                       "sys-monitor: ps_elapsed=%lu/%lu phy_elapsed=%lu/%lu m3_elapsed=%lu/%lu\r\n",
                       (unsigned long)status.started,
                       (unsigned long)status.enabled,
                       (unsigned long)sys_monitor_get_recovery_policy(),
                       (unsigned long)status.core[SYS_MONITOR_CORE_PS].magic_valid,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PS].stale,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PHY].magic_valid,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PHY].stale,
                       (unsigned long)status.core[SYS_MONITOR_CORE_M3].magic_valid,
                       (unsigned long)status.core[SYS_MONITOR_CORE_M3].stale,
                       (unsigned long)status.timeout_mask,
                       (unsigned long)status.reboot_count,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PS].elapsed_rtc,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PS].interval_rtc,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PHY].elapsed_rtc,
                       (unsigned long)status.core[SYS_MONITOR_CORE_PHY].interval_rtc,
                       (unsigned long)status.core[SYS_MONITOR_CORE_M3].elapsed_rtc,
                       (unsigned long)status.core[SYS_MONITOR_CORE_M3].interval_rtc);
        return pdFALSE;
    }

    if (prvCliParameterEquals(parameter, parameter_len, "enable"))
    {
        if (sys_monitor_enable() != 0)
        {
            (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                           "sys-monitor: task is not started\r\n");
        }
        else
        {
            (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                           "sys-monitor: enabled\r\n");
        }
        return pdFALSE;
    }

    if (prvCliParameterEquals(parameter, parameter_len, "disable"))
    {
        sys_monitor_disable();
        (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                       "sys-monitor: disabled\r\n");
        return pdFALSE;
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "usage: sys-monitor [enable|disable|status]\r\n");
    return pdFALSE;
}

static BaseType_t prvCliParameterEquals(const char *parameter, BaseType_t parameter_len, const char *expected)
{
    size_t expected_len;

    if ((parameter == NULL) || (expected == NULL) || (parameter_len <= 0))
    {
        return pdFALSE;
    }

    expected_len = strlen(expected);
    return ((size_t)parameter_len == expected_len) &&
           (strncmp(parameter, expected, expected_len) == 0);
}

static void __attribute__((noinline)) prvPanicTestStart(u560_panic_test_mode_t mode)
{
    prvPanicTestLevel1(mode);
}

static void __attribute__((noinline)) prvPanicTestLevel1(u560_panic_test_mode_t mode)
{
    prvPanicTestLevel2(mode);
}

static void __attribute__((noinline)) prvPanicTestLevel2(u560_panic_test_mode_t mode)
{
    prvPanicTestLevel3(mode);
}

static void __attribute__((noinline)) prvPanicTestLevel3(u560_panic_test_mode_t mode)
{
    prvPanicTestTrigger(mode);
}

static void __attribute__((noinline)) prvPanicTestTrigger(u560_panic_test_mode_t mode)
{
    volatile uint32_t value;

    switch (mode)
    {
    case U560_PANIC_TEST_ASSERT:
        configASSERT(0);
        break;
    case U560_PANIC_TEST_ABORT:
        abort();
        break;
    case U560_PANIC_TEST_UNDEF:
        __asm volatile(".word 0xE7F000F0");
        break;
    case U560_PANIC_TEST_PABORT:
        ((void (*)(void))0x10000000u)();
        break;
    case U560_PANIC_TEST_DABORT:
        value = *(volatile uint32_t *)0x10000000u;
        (void)value;
        break;
    case U560_PANIC_TEST_BACKTRACE:
        u560_dump_backtrace("panic-test",
                            (uintptr_t)__builtin_return_address(0),
                            u560_get_caller_frame_pointer());
        return;
    default:
        return;
    }

    for (;;)
    {
        __asm volatile("wfi");
    }
}

static BaseType_t prvPanicTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    u560_panic_test_mode_t mode;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (parameter == NULL)
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: panic_test <assert|abort|undef|pabort|dabort|bktrace>\r\n");
        return pdFALSE;
    }

    if (prvCliParameterEquals(parameter, parameter_len, "assert"))
    {
        mode = U560_PANIC_TEST_ASSERT;
        prvCliWriteString("Triggering configASSERT path...\r\n");
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "abort"))
    {
        mode = U560_PANIC_TEST_ABORT;
        prvCliWriteString("Triggering abort() path...\r\n");
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "undef"))
    {
        mode = U560_PANIC_TEST_UNDEF;
        prvCliWriteString("Triggering undefined instruction exception...\r\n");
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "pabort"))
    {
        mode = U560_PANIC_TEST_PABORT;
        prvCliWriteString("Triggering prefetch abort...\r\n");
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "dabort"))
    {
        mode = U560_PANIC_TEST_DABORT;
        prvCliWriteString("Triggering data abort...\r\n");
    }
    else if (prvCliParameterEquals(parameter, parameter_len, "bktrace") ||
             prvCliParameterEquals(parameter, parameter_len, "backtrace"))
    {
        mode = U560_PANIC_TEST_BACKTRACE;
        prvCliWriteString("Dumping call stack backtrace...\r\n");
    }
    else
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: panic_test <assert|abort|undef|pabort|dabort|bktrace>\r\n");
        return pdFALSE;
    }

    prvPanicTestStart(mode);

    if (mode == U560_PANIC_TEST_BACKTRACE)
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "backtrace complete\r\n");
    }
    else
    {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen, "panic_test returned unexpectedly\r\n");
    }

    return pdFALSE;
}

static void prvCliTask(void *pvParameters)
{
    char ch;
    char input[CLI_INPUT_MAX_LEN];
    size_t input_len = 0u;
    char previous = '\0';

    (void)pvParameters;
    s_cli_task_handle = xTaskGetCurrentTaskHandle();

    /* bw_mem/cache paths may use VFP/NEON codegen, register FPU context for this task. */
    portTASK_USES_FLOATING_POINT();

    memset(input, 0, sizeof(input));
    cli_app_emit_banner(prvCliWriteUart, NULL);
    cli_app_emit_prompt(prvCliWriteUart, NULL);
    (void)bsp_uart_rx_notify_register(prvCliUartRxNotify, s_cli_task_handle);

    for (;;)
    {
        if (!bsp_uart_getc_nonblock(&ch))
        {
            bsp_uart_rx_irq_enable();
            (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CLI_WIFI_LOSS_POLL_MS));
            continue;
        }

        if ((ch == '\n') && (previous == '\r'))
        {
            previous = '\n';
            continue;
        }
        previous = ch;
        if ((ch == '\r') || (ch == '\n'))
        {
            prvCliWriteString("\r\n");
            input[input_len] = '\0';

            if (input_len > 0u)
            {
                cli_app_process_line(prvCliWriteUart, NULL, input);
            }

            input_len = 0u;
            cli_app_emit_prompt(prvCliWriteUart, NULL);
            continue;
        }

        if ((ch == '\b') || (ch == 0x7Fu))
        {
            if (input_len > 0u)
            {
                input_len--;
                prvCliWriteString("\b \b");
            }
            continue;
        }

        if (isprint((unsigned char)ch) && (input_len < (CLI_INPUT_MAX_LEN - 1u)))
        {
            input[input_len++] = ch;
            if (io_output_enabled() != 0U)
            {
                bsp_uart_putc((int)ch);
            }
        }
    }
}

void cli_app_start(void)
{
    if (s_cli_lock != NULL)
    {
        return;
    }
    s_cli_lock = xSemaphoreCreateMutex();
    if (s_cli_lock == NULL)
    {
        io_printf("u560 boot: CLI mutex allocation failed\r\n");
        return;
    }

    (void)FreeRTOS_CLIRegisterCommand(&xTaskStatsCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xUptimeCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xVersionCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xClockDiagCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xVirtioDiagCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xCpIdleTxCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xFastNatDiagCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xTickCliCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xTopCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xVtickShowCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xTaskProfCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xHeapStatsCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xResetCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xRebootCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xSysMonitorCommand);
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB == 1)
    (void)FreeRTOS_CLIRegisterCommand(&xUsbDiagCommand);
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1)
    (void)FreeRTOS_CLIRegisterCommand(&xCplogModeCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xCplogDumpCommand);
#endif
#endif
    (void)FreeRTOS_CLIRegisterCommand(&xPanicTestCommand);
    cli_fs_register();
    mdm_chanctl_cli_register();
    u560_netmgr_register_cli();
#if defined(ENABLE_U560_CONTROL_PLANE) && (ENABLE_U560_CONTROL_PLANE == 1) && defined(ENABLE_U560_SLEEP) && (ENABLE_U560_SLEEP == 1)
    ap_sleep_cli_register();
#endif
    if ((U560_BOARD_UART3_LOG_ENABLE != 0) &&
        (xTaskCreate(prvCliTask, "cli", CLI_TASK_STACK_DEPTH, NULL, CLI_TASK_PRIORITY, NULL) != pdPASS))
    {
        io_printf("u560 boot: UART3 CLI task creation failed\r\n");
    }
}
