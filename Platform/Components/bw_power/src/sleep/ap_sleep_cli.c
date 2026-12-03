/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_sleep_cli.c
Description : CLI commands for AP sleep management.
History:
***************************************************************************/

#include "ap_sleep_cli.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "FreeRTOS_CLI.h"

#include "ap2syscore_comm.h"
#include "ap_sleep_ctrl.h"
#include "ap_light_sleep.h"
#include "mem_share.h"
#if defined(ENABLE_U560_CP_STATE_MONITOR) && (ENABLE_U560_CP_STATE_MONITOR == 1)
#include "u560_cp_state_monitor.h"
#endif

static BaseType_t prvPeriodSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvA7M3PingCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvCtxCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvDumpMemCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvSleepSentinelCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvDeepSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvLightSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvLightSleepCm3Command(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvCpDeepSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t prvCalIntervalCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);

static const CLI_Command_Definition_t xPeriodSleepCommand =
{
    "period_sleep",
    "period_sleep <ms>[,loop]:\r\n Arm deep sleep once or periodically\r\n"
    "period_sleep <ms> or <ms>,1:\r\n Sleep once for <ms>\r\n"
    "period_sleep <ms>,0:\r\n Sleep periodically with no loop limit\r\n"
    "period_sleep 0:\r\n Disable periodic deep sleep\r\n",
    prvPeriodSleepCommand,
    1
};

static const CLI_Command_Definition_t xA7M3PingCommand =
{
    "a7m3_ping",
    "a7m3_ping [value] [timeout_ms]:\r\n Send a SYS vserial ping from A7 to M3 and wait for pong\r\n",
    prvA7M3PingCommand,
    -1
};

static const CLI_Command_Definition_t xCtxCommand =
{
    "ctx",
    "ctx:\r\n Show retained deep sleep context snapshot\r\n",
    prvCtxCommand,
    0
};

static const CLI_Command_Definition_t xDumpMemCommand =
{
    "dump_mem",
    "dump_mem [off [words]]:\r\n Dump retained context raw words\r\n",
    prvDumpMemCommand,
    -1
};

static const CLI_Command_Definition_t xSleepSentinelCommand =
{
    "sleep_sentinel",
    "sleep_sentinel [ctrl]:\r\n Show or set AP deep-sleep sentinel control\r\n",
    prvSleepSentinelCommand,
    -1
};

static const CLI_Command_Definition_t xDeepSleepCommand =
{
    "deepsleep",
    "deepsleep [en|dis|status]:\r\n Enable or disable AP deep sleep and show AP status\r\n",
    prvDeepSleepCommand,
    -1
};

static const CLI_Command_Definition_t xLightSleepCommand =
{
    "lightsleep",
    "lightsleep [en|dis|status]:\r\n"
    " Enable or disable AP light sleep and show AP status\r\n"
    " en also enables tickless idle; CM3 messaging is controlled separately\r\n",
    prvLightSleepCommand,
    -1
};

static const CLI_Command_Definition_t xLightSleepCm3Command =
{
    "lightsleep_cm3",
    "lightsleep_cm3 [en|dis|status]:\r\n"
    " Control light-sleep requests to CM3; disabled by default\r\n",
    prvLightSleepCm3Command,
    -1
};

static const CLI_Command_Definition_t xCpDeepSleepCommand =
{
    "cpdslp",
    "cpdslp <en|dis|status>:\r\n"
    " Control CP PS/PHY deep-sleep; en arms\r\n"
    " the AP->CM3 PS wake doorbell\r\n",
    prvCpDeepSleepCommand,
    -1
};

static const CLI_Command_Definition_t xCalIntervalCommand =
{
    "calinterval",
    "calinterval [<ms>]:\r\n"
    " Show or set the arch-counter recalibration interval in ms\r\n"
    " Range 0..65535999; 0 disables re-arming; default 1800000 (30 min)\r\n",
    prvCalIntervalCommand,
    -1
};

static int prvParameterEquals(const char *parameter, BaseType_t parameter_len, const char *expected)
{
    size_t expected_len;

    if ((parameter == NULL) || (expected == NULL) || (parameter_len < 0))
    {
        return 0;
    }

    expected_len = strlen(expected);
    return ((size_t)parameter_len == expected_len) &&
           (strncmp(parameter, expected, expected_len) == 0);
}

static int prvParsePeriodArgs(const char *text, uint32_t *period_ms_out, uint32_t *loop_count_out)
{
    char temp[32];
    const char *comma;
    size_t left_len;

    if ((text == NULL) || (period_ms_out == NULL) || (loop_count_out == NULL)) {
        return -1;
    }

    while (*text == ' ') {
        text++;
    }

    comma = strchr(text, ',');
    if (comma == NULL) {
        *period_ms_out = (uint32_t)strtoul(text, NULL, 0);
        *loop_count_out = 1u;
        return 0;
    }

    left_len = (size_t)(comma - text);
    if ((left_len == 0u) || (left_len >= sizeof(temp))) {
        return -1;
    }

    memcpy(temp, text, left_len);
    temp[left_len] = '\0';
    *period_ms_out = (uint32_t)strtoul(temp, NULL, 0);
    *loop_count_out = (uint32_t)strtoul(comma + 1, NULL, 0);
    return 0;
}

static BaseType_t prvPeriodSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *param;
    BaseType_t param_len;
    char text[32];
    uint32_t period_ms;
    uint32_t loop_count;

    param = FreeRTOS_CLIGetParameter(pcCommandString, 1, &param_len);
    if ((param == NULL) || (param_len <= 0)) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: period_sleep <ms>[,loop]\r\n"
                       "  no loop or loop=1: sleep once\r\n"
                       "  loop=0: run periodically\r\n");
        return pdFALSE;
    }

    if ((size_t)param_len >= sizeof(text)) {
        param_len = (BaseType_t)(sizeof(text) - 1u);
    }
    memcpy(text, param, (size_t)param_len);
    text[param_len] = '\0';

    if (prvParsePeriodArgs(text, &period_ms, &loop_count) != 0) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "bad period arg: %s\r\n",
                       text);
        return pdFALSE;
    }

    if (period_ms == 0u) {
        ap_period_sleep_disable();
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "period sleep disabled\r\n");
        return pdFALSE;
    }

    if (!ap_sleep_is_ready()) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "deep sleep transport not ready\r\n");
        return pdFALSE;
    }

    ap_period_sleep_set(period_ms, loop_count);
    if (loop_count == 1u) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "single sleep armed: %lu ms\r\n",
                       (unsigned long)period_ms);
    } else if (loop_count != 0u) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "period sleep armed: %lu ms, loop=%lu\r\n",
                       (unsigned long)period_ms,
                       (unsigned long)loop_count);
    } else {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "period sleep armed: %lu ms\r\n",
                       (unsigned long)period_ms);
    }
    return pdFALSE;
}

static BaseType_t prvA7M3PingCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *param1;
    const char *param2;
    BaseType_t len1;
    BaseType_t len2;
    char text1[16];
    char text2[16];
    uint32_t value = 0x12345678u;
    uint32_t timeout_ms = 1000u;
    uint32_t reply_value = 0u;
    uint32_t reply_seq = 0u;
    int rc;

    if (!ap_sleep_is_ready()) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "a7m3 ping transport not ready\r\n");
        return pdFALSE;
    }

    param1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    param2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);

    if ((param1 != NULL) && (len1 > 0)) {
        if ((size_t)len1 >= sizeof(text1)) {
            len1 = (BaseType_t)(sizeof(text1) - 1u);
        }
        memcpy(text1, param1, (size_t)len1);
        text1[len1] = '\0';
        value = (uint32_t)strtoul(text1, NULL, 0);
    }

    if ((param2 != NULL) && (len2 > 0)) {
        if ((size_t)len2 >= sizeof(text2)) {
            len2 = (BaseType_t)(sizeof(text2) - 1u);
        }
        memcpy(text2, param2, (size_t)len2);
        text2[len2] = '\0';
        timeout_ms = (uint32_t)strtoul(text2, NULL, 0);
    }

    rc = ap2syscore_comm_ping(value, timeout_ms, &reply_value, &reply_seq);
    if (rc != 0) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "a7m3 ping failed rc=%d value=0x%08lx timeout=%lu\r\n",
                       rc,
                       (unsigned long)value,
                       (unsigned long)timeout_ms);
        return pdFALSE;
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "a7m3 pong ok value=0x%08lx seq=%lu\r\n",
                   (unsigned long)reply_value,
                   (unsigned long)reply_seq);
    return pdFALSE;
}

static BaseType_t prvCtxCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    (void)pcCommandString;
    (void)ap_sleep_format_ctx(pcWriteBuffer, xWriteBufferLen);
    return pdFALSE;
}

static BaseType_t prvDumpMemCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *param1;
    const char *param2;
    BaseType_t len1;
    BaseType_t len2;
    char text1[16];
    char text2[16];
    uint32_t offset_bytes = 0u;
    uint32_t word_count = 16u;

    param1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    param2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);

    if ((param1 != NULL) && (len1 > 0)) {
        if ((size_t)len1 >= sizeof(text1)) {
            len1 = (BaseType_t)(sizeof(text1) - 1u);
        }
        memcpy(text1, param1, (size_t)len1);
        text1[len1] = '\0';
        offset_bytes = (uint32_t)strtoul(text1, NULL, 0);
    }

    if ((param2 != NULL) && (len2 > 0)) {
        if ((size_t)len2 >= sizeof(text2)) {
            len2 = (BaseType_t)(sizeof(text2) - 1u);
        }
        memcpy(text2, param2, (size_t)len2);
        text2[len2] = '\0';
        word_count = (uint32_t)strtoul(text2, NULL, 0);
    }

    (void)ap_sleep_format_dump(pcWriteBuffer, xWriteBufferLen, offset_bytes, word_count);
    return pdFALSE;
}

static BaseType_t prvSleepSentinelCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *param1;
    BaseType_t len1;
    char text1[16];
    uint32_t control;
    uint32_t state;
    uint32_t hits;

    param1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    if ((param1 != NULL) && (len1 > 0)) {
        if ((size_t)len1 >= sizeof(text1)) {
            len1 = (BaseType_t)(sizeof(text1) - 1u);
        }
        memcpy(text1, param1, (size_t)len1);
        text1[len1] = '\0';
        ap_sleep_sentinel_set((uint32_t)strtoul(text1, NULL, 0));
    }

    ap_sleep_sentinel_get(&control, &state, &hits);
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "sleep sentinel ctrl=0x%08lx state=0x%08lx hits=%lu\r\n"
                   "tags: idle=0x%08lx entry=0x%08lx prepared=0x%08lx requested=0x%08lx deep=0x%08lx\r\n",
                   (unsigned long)control,
                   (unsigned long)state,
                   (unsigned long)hits,
                   (unsigned long)AP_SENTINEL_IDLE_SERVICE,
                   (unsigned long)AP_SENTINEL_SLEEP_ENTRY,
                   (unsigned long)AP_SENTINEL_SLEEP_PREPARED,
                   (unsigned long)AP_SENTINEL_SLEEP_REQUESTED,
                   (unsigned long)AP_SENTINEL_SLEEP_DEEP);
    return pdFALSE;
}

static BaseType_t prvDeepSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    uint32_t flags;
    size_t used;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if ((parameter != NULL) &&
        (prvParameterEquals(parameter, parameter_len, "en") ||
         prvParameterEquals(parameter, parameter_len, "on") ||
         prvParameterEquals(parameter, parameter_len, "enable")))
    {
        flags = ap_sleep_ctrl_get_flags() |
                AP_SLEEP_CTRL_FLAG_TICKLESS |
                AP_SLEEP_CTRL_FLAG_DEEP_SLEEP;
        ap_sleep_ctrl_set_flags(flags);
    }
    else if ((parameter != NULL) &&
             (prvParameterEquals(parameter, parameter_len, "dis") ||
              prvParameterEquals(parameter, parameter_len, "off") ||
              prvParameterEquals(parameter, parameter_len, "disable")))
    {
        flags = ap_sleep_ctrl_get_flags() & ~AP_SLEEP_CTRL_FLAG_DEEP_SLEEP;
        ap_period_sleep_disable();
        ap_sleep_ctrl_set_flags(flags);
    }
    else if ((parameter != NULL) && !prvParameterEquals(parameter, parameter_len, "status"))
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: deepsleep [en|dis|status]\r\n");
        return pdFALSE;
    }

    flags = ap_sleep_ctrl_get_flags();
    used = (size_t)snprintf(pcWriteBuffer,
                            xWriteBufferLen,
                            "ap deepsleep=%s flags=0x%08lx transport=%s\r\n",
                            ((flags & AP_SLEEP_CTRL_FLAG_DEEP_SLEEP) != 0U) ? "enabled" : "disabled",
                            (unsigned long)flags,
                            (ap_sleep_is_ready() != 0) ? "ready" : "not-ready");
    if ((used >= xWriteBufferLen) || (used == (size_t)-1))
    {
        return pdFALSE;
    }

#if defined(ENABLE_U560_CP_STATE_MONITOR) && (ENABLE_U560_CP_STATE_MONITOR == 1)
    (void)u560_cp_state_monitor_format_sleep(pcWriteBuffer + used,
                                              xWriteBufferLen - used);
#endif
    return pdFALSE;
}

static BaseType_t prvLightSleepCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    uint32_t flags;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if ((parameter != NULL) &&
        (prvParameterEquals(parameter, parameter_len, "en") ||
         prvParameterEquals(parameter, parameter_len, "on") ||
         prvParameterEquals(parameter, parameter_len, "enable")))
    {
        /* Tickless idle is the scheduling entry point for light sleep, so
         * enabling light sleep implies enabling it as well. */
        flags = ap_sleep_ctrl_get_flags() |
                AP_SLEEP_CTRL_FLAG_TICKLESS |
                AP_SLEEP_CTRL_FLAG_LIGHT_SLEEP;
        ap_sleep_ctrl_set_flags(flags);
    }
    else if ((parameter != NULL) &&
             (prvParameterEquals(parameter, parameter_len, "dis") ||
              prvParameterEquals(parameter, parameter_len, "off") ||
              prvParameterEquals(parameter, parameter_len, "disable")))
    {
        flags = ap_sleep_ctrl_get_flags() & ~AP_SLEEP_CTRL_FLAG_LIGHT_SLEEP;
        ap_sleep_ctrl_set_flags(flags);
    }
    else if ((parameter != NULL) && !prvParameterEquals(parameter, parameter_len, "status"))
    {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "usage: lightsleep [en|dis|status]\r\n");
        return pdFALSE;
    }

    flags = ap_sleep_ctrl_get_flags();
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "ap lightsleep=%s flags=0x%08lx cm3=%s transport=%s\r\n",
                   (ap_sleep_light_sleep_enabled() != 0) ? "enabled" : "disabled",
                   (unsigned long)flags,
                   (ap_light_sleep_cm3_enabled() != 0) ? "enabled" : "disabled",
                   (ap_sleep_is_ready() != 0) ? "ready" : "not-ready");
    return pdFALSE;
}

static BaseType_t prvLightSleepCm3Command(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if ((parameter != NULL) &&
        (prvParameterEquals(parameter, parameter_len, "en") ||
         prvParameterEquals(parameter, parameter_len, "on") ||
         prvParameterEquals(parameter, parameter_len, "enable"))) {
        ap_light_sleep_set_cm3_enabled(1u);
    } else if ((parameter != NULL) &&
               (prvParameterEquals(parameter, parameter_len, "dis") ||
                prvParameterEquals(parameter, parameter_len, "off") ||
                prvParameterEquals(parameter, parameter_len, "disable"))) {
        ap_light_sleep_set_cm3_enabled(0u);
    } else if ((parameter != NULL) && !prvParameterEquals(parameter, parameter_len, "status")) {
        (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                       "usage: lightsleep_cm3 [en|dis|status]\r\n");
        return pdFALSE;
    }

    (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                   "ap lightsleep cm3=%s transport=%s\r\n",
                   (ap_light_sleep_cm3_enabled() != 0) ? "enabled" : "disabled",
                   (ap_sleep_is_ready() != 0) ? "ready" : "not-ready");
    return pdFALSE;
}

static int prvCpShareIsValid(const volatile chip_common_mem_share_ctl_t *share)
{
    return (share != NULL) &&
           (((uint32_t)share->magic_version & 0xffffff00u) == 0x5a5b5c00u);
}

static BaseType_t prvCpDeepSleepSetCommand(char *pcWriteBuffer,
                                            size_t xWriteBufferLen,
                                            uint16_t key,
                                            uint32_t wake_enable)
{
    volatile chip_common_mem_share_ctl_t *share = getChipCommonMemShrCtrl();
    uint16_t readback;

    if (prvCpShareIsValid(share) == 0) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cp deepsleep shared memory unavailable magic=0x%08lx\r\n",
                       (unsigned long)((share != NULL) ? share->magic_version : 0u));
        return pdFALSE;
    }

    share->ap_deepsleep_en_key = key;
    readback = share->ap_deepsleep_en_key;
    if (readback != key) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cp deepsleep key write failed wrote=0x%04x read=0x%04x\r\n",
                       (unsigned int)key,
                       (unsigned int)readback);
        return pdFALSE;
    }

    ap2syscore_comm_set_wake_ps_enabled(wake_enable);

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "cp deepsleep=%s key=0x%04x wake_ps=%s\r\n",
                   (key == CHIP_AP_DEEPSLEEP_EN_KEY) ? "enabled" : "disabled",
                   (unsigned int)readback,
                   (ap2syscore_comm_get_wake_ps_enabled() != 0) ? "enabled" : "disabled");
    return pdFALSE;
}

static BaseType_t prvCpDeepSleepStatus(char *pcWriteBuffer, size_t xWriteBufferLen)
{
    volatile const chip_common_mem_share_ctl_t *share = getChipCommonMemShrCtrl();
    uint16_t key;

    if (prvCpShareIsValid(share) == 0) {
        (void)snprintf(pcWriteBuffer,
                       xWriteBufferLen,
                       "cp deepsleep shared memory unavailable magic=0x%08lx\r\n",
                       (unsigned long)((share != NULL) ? share->magic_version : 0u));
        return pdFALSE;
    }

    key = share->ap_deepsleep_en_key;
    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "cp deepsleep=%s key=0x%04x expected=0x%04x wake_ps=%s\r\n",
                   (key == CHIP_AP_DEEPSLEEP_EN_KEY) ? "enabled" : "disabled",
                   (unsigned int)key,
                   (unsigned int)CHIP_AP_DEEPSLEEP_EN_KEY,
                   (ap2syscore_comm_get_wake_ps_enabled() != 0) ? "enabled" : "disabled");
    return pdFALSE;
}

static BaseType_t prvCpDeepSleepCommand(char *pcWriteBuffer,
                                        size_t xWriteBufferLen,
                                        const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (prvParameterEquals(parameter, parameter_len, "en")) {
        return prvCpDeepSleepSetCommand(pcWriteBuffer,
                                        xWriteBufferLen,
                                        CHIP_AP_DEEPSLEEP_EN_KEY,
                                        1u);
    }
    if (prvParameterEquals(parameter, parameter_len, "dis")) {
        return prvCpDeepSleepSetCommand(pcWriteBuffer, xWriteBufferLen, 0u, 0u);
    }
    if (prvParameterEquals(parameter, parameter_len, "status")) {
        return prvCpDeepSleepStatus(pcWriteBuffer, xWriteBufferLen);
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "usage: cpdslp <en|dis|status>\r\n"
                   "  en     enable CP deep-sleep and AP->CM3 PS wake\r\n"
                   "  dis    disable both paths\r\n");
    return pdFALSE;
}

static BaseType_t prvCalIntervalCommand(char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    const char *parameter;
    BaseType_t parameter_len = 0;
    char temp[16];
    size_t copy_len;
    char *end;
    unsigned long interval_ms;

    parameter = FreeRTOS_CLIGetParameter(pcCommandString, 1, &parameter_len);
    if (parameter != NULL) {
        if ((parameter_len <= 0) || ((size_t)parameter_len >= sizeof(temp))) {
            goto invalid_interval;
        }
        copy_len = (size_t)parameter_len;
        memcpy(temp, parameter, copy_len);
        temp[copy_len] = '\0';
        interval_ms = strtoul(temp, &end, 0);
        if ((temp[0] == '-') || (end == temp) || (*end != '\0') ||
            (interval_ms > AP_ARCH_COUNTER_RECAL_INTERVAL_MS_MAX) ||
            (ap_arch_counter_calibration_set_interval_ms((uint32_t)interval_ms) != 0)) {
            goto invalid_interval;
        }
    }

    (void)snprintf(pcWriteBuffer,
                   xWriteBufferLen,
                   "cal interval=%lu ms\r\n",
                   (unsigned long)ap_arch_counter_calibration_get_interval_ms());
    return pdFALSE;

invalid_interval:
    (void)snprintf(pcWriteBuffer, xWriteBufferLen,
                   "usage: calinterval [0..%lu] ms\r\n",
                   (unsigned long)AP_ARCH_COUNTER_RECAL_INTERVAL_MS_MAX);
    return pdFALSE;
}

const char *ap_sleep_cli_canonicalize_line(const char *input, char *scratch, unsigned long scratch_len)
{
    const char *value;
    int n;

    if ((input == NULL) || (scratch == NULL) || (scratch_len == 0u)) {
        return input;
    }

    if (strncmp(input, "period_sleep=", 13) == 0) {
        value = input + 13;
        n = snprintf(scratch, (size_t)scratch_len, "period_sleep %s", value);
        if ((n > 0) && ((unsigned long)n < scratch_len)) {
            return scratch;
        }
    }

    if (strncmp(input, "a7m3_ping=", 10) == 0) {
        value = input + 10;
        n = snprintf(scratch, (size_t)scratch_len, "a7m3_ping %s", value);
        if ((n > 0) && ((unsigned long)n < scratch_len)) {
            return scratch;
        }
    }

    if (strncmp(input, "deepsleep=", 10) == 0) {
        value = input + 10;
        n = snprintf(scratch, (size_t)scratch_len, "deepsleep %s", value);
        if ((n > 0) && ((unsigned long)n < scratch_len)) {
            return scratch;
        }
    }

    if (strncmp(input, "lightsleep=", 11) == 0) {
        value = input + 11;
        n = snprintf(scratch, (size_t)scratch_len, "lightsleep %s", value);
        if ((n > 0) && ((unsigned long)n < scratch_len)) {
            return scratch;
        }
    }

    return input;
}

void ap_sleep_cli_register(void)
{
    (void)FreeRTOS_CLIRegisterCommand(&xPeriodSleepCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xA7M3PingCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xCtxCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xDumpMemCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xSleepSentinelCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xDeepSleepCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xLightSleepCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xLightSleepCm3Command);
    (void)FreeRTOS_CLIRegisterCommand(&xCpDeepSleepCommand);
    (void)FreeRTOS_CLIRegisterCommand(&xCalIntervalCommand);
}

