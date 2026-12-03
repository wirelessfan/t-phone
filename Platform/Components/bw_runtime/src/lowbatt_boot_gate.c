/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : lowbatt_boot_gate.c
Description : Battery checks before normal boot.
History:
***************************************************************************/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "basic_io.h"

#include "poweroff_charge.h"
#include "poweroff_charge_internal.h"
#include "u560_vserial.h"
#include "ap2syscore_comm.h"

#define LOWBATT_GATE_WARN_TOTAL_MS     3000u
#define LOWBATT_GATE_BLINK_ON_MS       500u
#define LOWBATT_GATE_BLINK_OFF_MS      500u
#define LOWBATT_GATE_QUERY_TIMEOUT_MS  300u
#define LOWBATT_GATE_QUERY_POLL_STEP_MS 5u
#define LOWBATT_GATE_QUERY_RETRIES     6u
#define LOWBATT_GATE_RETRY_DELAY_MS    100u
#define LOWBATT_GATE_ADC_MIN           1000u
#define LOWBATT_GATE_ADC_MAX           0xFFFu

typedef struct
{
    bw_m3a7_msg_hdr_t hdr;
    bw_m3a7_msg_3u32_t payload;
} lowbatt_gate_frame_t;

static int lowbatt_gate_send_msg(uint16_t type,
                                 uint32_t para0,
                                 uint32_t para1,
                                 uint32_t para2)
{
    lowbatt_gate_frame_t frame;

    frame.hdr.magic = BW_M3A7_MSG_MAGIC;
    frame.hdr.type = type;
    frame.hdr.len = (uint16_t)sizeof(frame.payload);
    frame.payload.para0 = para0;
    frame.payload.para1 = para1;
    frame.payload.para2 = para2;

    return u560_vserial_write_frame(U560_VSERIAL_LINE_SYS, &frame, sizeof(frame));
}

static int lowbatt_gate_parse_frame(const uint8_t *acc, size_t acc_len,
                                    uint16_t want_type,
                                    bw_m3a7_msg_3u32_t *words,
                                    size_t *consumed)
{
    uint32_t magic;

    if (acc_len < sizeof(bw_m3a7_msg_hdr_t))
    {
        return 0;
    }

    memcpy(&magic, acc, sizeof(magic));
    if (magic != BW_M3A7_MSG_MAGIC)
    {
        *consumed = 1u;
        return -1;
    }

    {
        uint16_t type;
        uint16_t len;

        memcpy(&type, acc + offsetof(bw_m3a7_msg_hdr_t, type), sizeof(type));
        memcpy(&len, acc + offsetof(bw_m3a7_msg_hdr_t, len), sizeof(len));

        if (acc_len < (sizeof(bw_m3a7_msg_hdr_t) + (size_t)len))
        {
            return 0;
        }

        *consumed = sizeof(bw_m3a7_msg_hdr_t) + (size_t)len;
        if ((type == want_type) && (len >= sizeof(*words)))
        {
            memcpy(words, acc + sizeof(bw_m3a7_msg_hdr_t), sizeof(*words));
            return 1;
        }
        return -2;
    }
}

static int lowbatt_gate_query_battery(uint32_t *adc_out, uint32_t seq)
{
    uint8_t acc[64];
    size_t acc_len = 0u;
    uint32_t elapsed_ms = 0u;

    u560_vserial_flush_rx(U560_VSERIAL_LINE_SYS);

    if (lowbatt_gate_send_msg(BW_M3A7_MSG_BATTERY_STATE, 0u, seq, 0u) != 0)
    {
        return 0;
    }

    while (elapsed_ms < LOWBATT_GATE_QUERY_TIMEOUT_MS)
    {
        int n = u560_vserial_read(U560_VSERIAL_LINE_SYS,
                                  acc + acc_len, sizeof(acc) - acc_len,
                                  0u);

        if (n > 0)
        {
            acc_len += (size_t)n;
        }

        while (acc_len > 0u)
        {
            bw_m3a7_msg_3u32_t words;
            size_t consumed = 0u;
            int rc = lowbatt_gate_parse_frame(acc, acc_len,
                                              BW_M3A7_MSG_BATTERY_STATE,
                                              &words, &consumed);

            if (rc == 1)
            {
                *adc_out = words.para0;
                return 1;
            }
            if ((rc == 0) || (consumed == 0u))
            {
                break;
            }

            memmove(acc, acc + consumed, acc_len - consumed);
            acc_len -= consumed;
        }

        usleep(LOWBATT_GATE_QUERY_POLL_STEP_MS * 1000u);
        elapsed_ms += LOWBATT_GATE_QUERY_POLL_STEP_MS;
    }

    return 0;
}

int lowbatt_boot_gate_should_block(void)
{
    uint32_t adc = 0u;
    uint32_t mv;
    uint32_t attempt;

    if (!pwr_common_board_lowbatt_boot_gate_enabled())
    {
        return 0;
    }

    if (u560_vserial_init_default() != 0)
    {
        io_printf("LowBatt gate: vserial init failed, fail open\r\n");
        return 0;
    }

    for (attempt = 0u; attempt < LOWBATT_GATE_QUERY_RETRIES; attempt++)
    {
        if (lowbatt_gate_query_battery(&adc, attempt + 1u) != 0)
        {
            break;
        }
        usleep(LOWBATT_GATE_RETRY_DELAY_MS * 1000u);
    }

    if (attempt >= LOWBATT_GATE_QUERY_RETRIES)
    {
        io_printf("LowBatt gate: no battery response after %lu retries, fail open\r\n",
                  (unsigned long)LOWBATT_GATE_QUERY_RETRIES);
        return 0;
    }

    if ((adc < LOWBATT_GATE_ADC_MIN) || (adc > LOWBATT_GATE_ADC_MAX))
    {
        io_printf("LowBatt gate: invalid battery sample (adc=0x%03lx), fail open\r\n",
                  (unsigned long)adc);
        return 0;
    }

    if (pwr_common_charger_is_plugged())
    {
        io_printf("LowBatt gate: charger present, allow boot\r\n");
        return 0;
    }

    mv = pwr_common_battery_adc_to_mv(adc);
    if (mv < pwr_common_board_lowbatt_boot_gate_mv())
    {
        io_printf("LowBatt gate: battery %lumV (adc=0x%03lx) below boot gate %lumV\r\n",
                  (unsigned long)mv,
                  (unsigned long)adc,
                  (unsigned long)pwr_common_board_lowbatt_boot_gate_mv());
        return 1;
    }

    io_printf("LowBatt gate: battery %lumV (adc=0x%03lx), allow boot\r\n",
              (unsigned long)mv,
              (unsigned long)adc);
    return 0;
}

void lowbatt_boot_gate_block(void)
{
    uint32_t action = SYS_POWER_OFF;
    uint32_t elapsed = 0u;
    uint8_t sent = 0u;

    io_printf("LowBatt gate: low battery without charger, warn then power off\r\n");


    while (elapsed < LOWBATT_GATE_WARN_TOTAL_MS)
    {
        pwr_common_board_lowbatt_warn_led(1);
        usleep(LOWBATT_GATE_BLINK_ON_MS * 1000u);
        pwr_common_board_lowbatt_warn_led(0);
        usleep(LOWBATT_GATE_BLINK_OFF_MS * 1000u);
        elapsed += LOWBATT_GATE_BLINK_ON_MS + LOWBATT_GATE_BLINK_OFF_MS;

        if (pwr_common_charger_is_plugged())
        {
            action = RESET_CHARGER;
            io_printf("LowBatt gate: charger inserted during warning, reboot to charge mode\r\n");
            break;
        }
    }


    for (;;)
    {
        int rc = lowbatt_gate_send_msg(BW_M3A7_MSG_PWROFF_RESET_CTRL,
                                       action, 0u, 0u);

        if (rc != 0)
        {
            io_printf("LowBatt gate: send failed (rc=%ld), retry\r\n", (long)rc);
        }
        else if (sent == 0u)
        {
            sent = 1u;
            io_printf("LowBatt gate: power-off request sent (action=%lu), waiting for CM3\r\n",
                      (unsigned long)action);
        }

        usleep(1000u * 1000u);
    }
}
