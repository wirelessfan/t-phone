#ifndef U560_SYSTEM_TIME_SERVICE_H
#define U560_SYSTEM_TIME_SERVICE_H

#include <stdint.h>

typedef enum {
    U560_TIME_SOURCE_DEFAULT = 0,
    U560_TIME_SOURCE_RESTORED = 1,
    U560_TIME_SOURCE_MANUAL = 2,
    U560_TIME_SOURCE_NTP = 3,
} u560_time_source_t;

typedef struct {
    int year;
    int month;
    int day;
    int hour;
    int minute;
    int second;
} u560_wall_clock_t;

typedef struct {
    uint64_t current_utc_sec;
    uint64_t last_persisted_utc_sec;
    uint64_t last_ntp_utc_sec;
    uint64_t last_manual_utc_sec;
    u560_time_source_t source;
    uint8_t ntp_enabled;
    uint8_t sync_in_progress;
    uint8_t network_ready;
    uint8_t sntp_running;
} u560_system_time_status_t;

int u560_system_time_init(void);
int u560_system_time_start(void);
void u560_system_time_set_ntp_enabled(int enabled);
void u560_system_time_notify_network_ready(int ready);
int  u560_system_time_is_network_ready(void);
void u560_system_time_request_ntp_sync(void);
int u560_system_time_set_current_utc(uint64_t utc_sec, u560_time_source_t source);
void u560_system_time_request_persist(void);
int u560_system_time_flush_now(void);
int u560_system_time_get_status(u560_system_time_status_t *status);
void u560_system_time_apply_sntp(uint32_t utc_sec);
void u560_system_time_export_sntp(uint32_t *sec, uint32_t *usec);
int u560_system_time_local_to_utc(const u560_wall_clock_t *local_time, int timezone_hours, uint64_t *utc_sec_out);
int u560_system_time_utc_to_local(uint64_t utc_sec, int timezone_hours, u560_wall_clock_t *local_time_out);

#endif