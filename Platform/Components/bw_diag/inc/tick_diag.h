/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tick_diag.h
Description : RTOS tick and sleep timing diagnostics.
History:
***************************************************************************/

#ifndef U560_TICK_DIAG_H
#define U560_TICK_DIAG_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    unsigned int gic_id;
    unsigned int priority;
    unsigned int counter_freq_hz;
    unsigned int fallback_freq_hz;
    unsigned int tick_rate_hz;
    unsigned int reload_count;
    unsigned int control;
    int configured;
    int tickless_runtime_enabled;
    unsigned int tickless_attempts;
    unsigned int tickless_complete_sleeps;
    unsigned int tickless_deep_sleeps;
    unsigned int tickless_abort_sleeps;
    unsigned int tickless_idle_aborts;
    unsigned int tickless_short_expected;
    unsigned int tickless_elapsed_ticks;
    unsigned int tickless_expected_ticks;
    unsigned long long tickless_elapsed_counts;
    unsigned long long tickless_expected_counts;
    unsigned long long tickless_window_counts;
    unsigned long long light_sleep_counts;
    unsigned int light_sleep_entries;
} u560_tick_diag_t;

void u560_tick_get_diag(u560_tick_diag_t *diag);
void u560_tick_diag_reset(void);
/* Called with IRQ masked, once per WFI executed by the light-sleep path. */
void u560_tick_note_light_sleep(unsigned long long counts);

#ifdef __cplusplus
}
#endif

#endif /* U560_TICK_DIAG_H */
