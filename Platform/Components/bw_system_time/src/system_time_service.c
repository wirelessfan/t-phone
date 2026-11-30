#include "system_time_service.h"

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "lfs.h"
#include "lwip/apps/sntp.h"
#include "lwip/tcpip.h"
#include "nand_lfs_port.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern int io_printf(const char *fmt, ...);

#define U560_TIME_LOG(fmt, ...) io_printf("u560 time: " fmt "\r\n", ##__VA_ARGS__)

#define U560_TIME_TASK_STACK            2048U
#define U560_TIME_TASK_PRIO             (tskIDLE_PRIORITY + 2)
#define U560_TIME_DIR                   "/time"
#define U560_TIME_STATE_PATH            "/time/state.bin"
#define U560_TIME_NTP_SERVERS_PATH      "/time/ntp_servers.txt"
#define U560_TIME_STATE_MAGIC           0x54494D45u
#define U560_TIME_STATE_VERSION         1u
#define U560_TIME_SERVER_COUNT          4u
#define U560_TIME_SERVER_NAME_LEN       64u
#define U560_TIME_DEFAULT_TZ_HOURS      8
#define U560_TIME_NOTIFY_CONTROL        (1UL << 0)
#define U560_TIME_NOTIFY_PERSIST        (1UL << 1)

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t source;
    uint8_t reserved0;
    uint64_t current_utc_sec;
    uint64_t last_persisted_utc_sec;
    uint64_t last_ntp_utc_sec;
    uint64_t last_manual_utc_sec;
    uint8_t reserved[32];
} u560_time_state_file_t;

static SemaphoreHandle_t g_time_lock;
static TaskHandle_t g_time_task;
static uint64_t g_base_utc_sec;
static TickType_t g_base_tick;
static uint64_t g_last_persisted_utc_sec;
static uint64_t g_last_ntp_utc_sec;
static uint64_t g_last_manual_utc_sec;
static u560_time_source_t g_source = U560_TIME_SOURCE_DEFAULT;
static uint8_t g_ntp_enabled = 1;
static uint8_t g_sync_in_progress;
static uint8_t g_network_ready;
static uint8_t g_sntp_running;
static uint8_t g_sync_requested;
static uint8_t g_restart_sntp;
static uint8_t g_force_persist;
static uint8_t g_initialized;
static char g_ntp_servers[U560_TIME_SERVER_COUNT][U560_TIME_SERVER_NAME_LEN];
static size_t g_ntp_server_count;

static const char *const s_default_ntp_servers[U560_TIME_SERVER_COUNT] = {
    "ntp.aliyun.com",
    "cn.pool.ntp.org",
    "pool.ntp.org",
    "time.windows.com",
};

static const char *u560_time_source_name(u560_time_source_t source)
{
    switch (source) {
    case U560_TIME_SOURCE_RESTORED:
        return "restored";
    case U560_TIME_SOURCE_MANUAL:
        return "manual";
    case U560_TIME_SOURCE_NTP:
        return "ntp";
    case U560_TIME_SOURCE_DEFAULT:
    default:
        return "default";
    }
}

static int u560_time_is_leap_year(int year)
{
    return ((year % 4) == 0 && (year % 100) != 0) || ((year % 400) == 0);
}

static int u560_time_days_in_month(int year, int month)
{
    static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    if (month < 1 || month > 12) return 0;
    if (month == 2 && u560_time_is_leap_year(year)) return 29;
    return days[month - 1];
}

static int64_t u560_time_days_from_civil(int year, unsigned int month, unsigned int day)
{
    int64_t era;
    unsigned int yoe;
    int doy;
    unsigned int doe;
    int month_index;

    year -= (month <= 2u) ? 1 : 0;
    era = (year >= 0) ? (year / 400) : ((year - 399) / 400);
    yoe = (unsigned int)(year - (int)(era * 400));
    month_index = (int)month + ((month > 2u) ? -3 : 9);
    doy = (153 * month_index + 2) / 5 + (int)day - 1;
    doe = yoe * 365u + yoe / 4u - yoe / 100u + (unsigned int)doy;
    return era * 146097 + (int64_t)doe - 719468;
}

static void u560_time_civil_from_days(int64_t z, int *year, int *month, int *day)
{
    int64_t era;
    unsigned int doe;
    unsigned int yoe;
    unsigned int doy;
    unsigned int mp;
    unsigned int day_value;
    int month_value;
    int year_value;

    z += 719468;
    era = (z >= 0) ? (z / 146097) : ((z - 146096) / 146097);
    doe = (unsigned int)(z - era * 146097);
    yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    year_value = (int)(yoe + (unsigned int)(era * 400));
    doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    mp = (5u * doy + 2u) / 153u;
    day_value = doy - (153u * mp + 2u) / 5u + 1u;
    month_value = (int)mp + ((mp < 10u) ? 3 : -9);
    year_value += (month_value <= 2) ? 1 : 0;

    *year = year_value;
    *month = (int)month_value;
    *day = (int)day_value;
}

static int u560_time_wall_to_unix_utc(const u560_wall_clock_t *wall_time, uint64_t *utc_sec_out)
{
    int64_t days;
    int64_t total;

    if (wall_time == NULL || utc_sec_out == NULL) return -1;
    if (wall_time->year < 1970 || wall_time->year > 2099) return -1;
    if (wall_time->month < 1 || wall_time->month > 12) return -1;
    if (wall_time->day < 1 || wall_time->day > u560_time_days_in_month(wall_time->year, wall_time->month)) return -1;
    if (wall_time->hour < 0 || wall_time->hour > 23) return -1;
    if (wall_time->minute < 0 || wall_time->minute > 59) return -1;
    if (wall_time->second < 0 || wall_time->second > 59) return -1;

    days = u560_time_days_from_civil(wall_time->year, (unsigned int)wall_time->month, (unsigned int)wall_time->day);
    total = days * 86400 + wall_time->hour * 3600 + wall_time->minute * 60 + wall_time->second;
    if (total < 0) return -1;

    *utc_sec_out = (uint64_t)total;
    return 0;
}

static void u560_time_unix_to_wall_utc(uint64_t utc_sec, u560_wall_clock_t *wall_time_out)
{
    int64_t days;
    int64_t seconds_of_day;

    days = (int64_t)(utc_sec / 86400u);
    seconds_of_day = (int64_t)(utc_sec % 86400u);
    u560_time_civil_from_days(days, &wall_time_out->year, &wall_time_out->month, &wall_time_out->day);
    wall_time_out->hour = (int)(seconds_of_day / 3600);
    wall_time_out->minute = (int)((seconds_of_day % 3600) / 60);
    wall_time_out->second = (int)(seconds_of_day % 60);
}

static uint64_t u560_time_default_utc(void)
{
    u560_wall_clock_t default_local = { 2026, 7, 1, 0, 0, 0 };
    uint64_t utc_sec = 0;

    if (u560_system_time_local_to_utc(&default_local, U560_TIME_DEFAULT_TZ_HOURS, &utc_sec) != 0) {
        return 0;
    }
    return utc_sec;
}

static int u560_time_lock(void)
{
    if (g_time_lock == NULL) return 0;
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) return 0;
    return (xSemaphoreTake(g_time_lock, portMAX_DELAY) == pdTRUE) ? 0 : -1;
}

static void u560_time_unlock(void)
{
    if (g_time_lock == NULL) return;
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) return;
    xSemaphoreGive(g_time_lock);
}

static void u560_time_notify_task(uint32_t notify_bits)
{
    if (g_time_task == NULL) return;
    (void)xTaskNotify(g_time_task, notify_bits, eSetBits);
}

static uint64_t u560_time_current_utc_locked(TickType_t now_tick)
{
    TickType_t delta_ticks = now_tick - g_base_tick;
    return g_base_utc_sec + (uint64_t)(delta_ticks / configTICK_RATE_HZ);
}

static void u560_time_set_current_locked(uint64_t utc_sec, u560_time_source_t source)
{
    g_base_utc_sec = utc_sec;
    g_base_tick = xTaskGetTickCount();
    g_source = source;
    if (source == U560_TIME_SOURCE_MANUAL) {
        g_last_manual_utc_sec = utc_sec;
    } else if (source == U560_TIME_SOURCE_NTP) {
        g_last_ntp_utc_sec = utc_sec;
        g_sync_in_progress = 0;
    }
    g_force_persist = 1;
}

static int u560_time_ensure_dir(void)
{
    int err;

    if (!g_lfs_data_mounted) return -1;
    err = lfs_mkdir(&g_lfs_data, U560_TIME_DIR);
    if (err != LFS_ERR_OK && err != LFS_ERR_EXIST) return -1;
    return 0;
}

static void u560_time_load_default_servers(void)
{
    size_t i;

    memset(g_ntp_servers, 0, sizeof(g_ntp_servers));
    for (i = 0; i < U560_TIME_SERVER_COUNT; ++i) {
        strncpy(g_ntp_servers[i], s_default_ntp_servers[i], U560_TIME_SERVER_NAME_LEN - 1u);
    }
    g_ntp_server_count = U560_TIME_SERVER_COUNT;
}

static void u560_time_write_default_server_file(void)
{
    lfs_file_t file;
    size_t i;

    if (u560_time_ensure_dir() != 0) return;
    if (lfs_file_open(&g_lfs_data, &file, U560_TIME_NTP_SERVERS_PATH, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) != LFS_ERR_OK) {
        return;
    }
    for (i = 0; i < g_ntp_server_count; ++i) {
        (void)lfs_file_write(&g_lfs_data, &file, g_ntp_servers[i], strlen(g_ntp_servers[i]));
        (void)lfs_file_write(&g_lfs_data, &file, "\n", 1);
    }
    (void)lfs_file_close(&g_lfs_data, &file);
}

static void u560_time_load_servers(void)
{
    lfs_file_t file;
    lfs_ssize_t read_len;
    char buffer[U560_TIME_SERVER_COUNT * U560_TIME_SERVER_NAME_LEN];
    char *cursor;
    size_t count = 0;

    u560_time_load_default_servers();
    if (!g_lfs_data_mounted || u560_time_ensure_dir() != 0) {
        return;
    }
    if (lfs_file_open(&g_lfs_data, &file, U560_TIME_NTP_SERVERS_PATH, LFS_O_RDONLY) != LFS_ERR_OK) {
        u560_time_write_default_server_file();
        return;
    }

    memset(buffer, 0, sizeof(buffer));
    read_len = lfs_file_read(&g_lfs_data, &file, buffer, sizeof(buffer) - 1u);
    (void)lfs_file_close(&g_lfs_data, &file);
    if (read_len <= 0) {
        u560_time_write_default_server_file();
        return;
    }

    memset(g_ntp_servers, 0, sizeof(g_ntp_servers));
    cursor = buffer;
    while (*cursor != '\0' && count < U560_TIME_SERVER_COUNT) {
        char *line = cursor;
        size_t line_len;

        while (*cursor != '\0' && *cursor != '\n' && *cursor != '\r') {
            ++cursor;
        }
        line_len = (size_t)(cursor - line);
        while (*cursor == '\n' || *cursor == '\r') {
            *cursor = '\0';
            ++cursor;
        }
        if (line_len == 0 || line[0] == '#') {
            continue;
        }
        while (line_len > 0 && (line[line_len - 1u] == ' ' || line[line_len - 1u] == '\t')) {
            line[--line_len] = '\0';
        }
        while (*line == ' ' || *line == '\t') {
            ++line;
        }
        if (*line == '\0' || *line == '#') {
            continue;
        }
        strncpy(g_ntp_servers[count], line, U560_TIME_SERVER_NAME_LEN - 1u);
        ++count;
    }

    if (count == 0) {
        u560_time_load_default_servers();
        u560_time_write_default_server_file();
        return;
    }
    g_ntp_server_count = count;
}

static int u560_time_read_state(void)
{
    u560_time_state_file_t state_file;
    lfs_file_t file;
    lfs_ssize_t read_len;

    if (!g_lfs_data_mounted || u560_time_ensure_dir() != 0) {
        return -1;
    }
    if (lfs_file_open(&g_lfs_data, &file, U560_TIME_STATE_PATH, LFS_O_RDONLY) != LFS_ERR_OK) {
        return -1;
    }

    memset(&state_file, 0, sizeof(state_file));
    read_len = lfs_file_read(&g_lfs_data, &file, &state_file, sizeof(state_file));
    (void)lfs_file_close(&g_lfs_data, &file);
    if (read_len != (lfs_ssize_t)sizeof(state_file)) return -1;
    if (state_file.magic != U560_TIME_STATE_MAGIC || state_file.version != U560_TIME_STATE_VERSION) return -1;

    g_base_utc_sec = state_file.current_utc_sec;
    g_base_tick = 0;
    g_last_persisted_utc_sec = state_file.last_persisted_utc_sec;
    g_last_ntp_utc_sec = state_file.last_ntp_utc_sec;
    g_last_manual_utc_sec = state_file.last_manual_utc_sec;
    g_source = U560_TIME_SOURCE_RESTORED;
    return 0;
}

static int u560_time_write_state_snapshot(const u560_time_state_file_t *state_file)
{
    lfs_file_t file;

    if (!g_lfs_data_mounted || u560_time_ensure_dir() != 0) {
        return -1;
    }
    if (lfs_file_open(&g_lfs_data, &file, U560_TIME_STATE_PATH, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) != LFS_ERR_OK) {
        return -1;
    }
    if (lfs_file_write(&g_lfs_data, &file, state_file, sizeof(*state_file)) != (lfs_ssize_t)sizeof(*state_file)) {
        (void)lfs_file_close(&g_lfs_data, &file);
        return -1;
    }
    if (lfs_file_close(&g_lfs_data, &file) != LFS_ERR_OK) {
        return -1;
    }
    return 0;
}

static int u560_time_persist_locked(void)
{
    u560_time_state_file_t state_file;
    TickType_t now_tick = xTaskGetTickCount();

    memset(&state_file, 0, sizeof(state_file));
    state_file.magic = U560_TIME_STATE_MAGIC;
    state_file.version = U560_TIME_STATE_VERSION;
    state_file.source = (uint8_t)g_source;
    state_file.current_utc_sec = u560_time_current_utc_locked(now_tick);
    state_file.last_persisted_utc_sec = state_file.current_utc_sec;
    state_file.last_ntp_utc_sec = g_last_ntp_utc_sec;
    state_file.last_manual_utc_sec = g_last_manual_utc_sec;

    if (u560_time_write_state_snapshot(&state_file) != 0) {
        g_force_persist = 0u;
        U560_TIME_LOG("persist warning: write failed");
        return -1;
    }

    g_last_persisted_utc_sec = state_file.current_utc_sec;
    g_force_persist = 0;
    return 0;
}

static void u560_time_configure_sntp_servers(void)
{
    size_t i;

    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    for (i = 0; i < g_ntp_server_count; ++i) {
        sntp_setservername((u8_t)i, g_ntp_servers[i]);
    }
}

static void u560_time_tcpip_sntp_control(void *ctx)
{
    uintptr_t start = (uintptr_t)ctx;

    if (sntp_enabled()) {
        sntp_stop();
    }
    if (start != 0u) {
        u560_time_configure_sntp_servers();
        sntp_init();
    }
}

static int u560_time_schedule_sntp_control(int start)
{
    return (tcpip_callback(u560_time_tcpip_sntp_control, (void *)(uintptr_t)(start ? 1u : 0u)) == ERR_OK) ? 0 : -1;
}

static void u560_time_task_main(void *arg)
{
    (void)arg;

    for (;;) {
        uint32_t notify_value = 0;
        int start_sntp = 0;
        int stop_sntp = 0;
        int persist_time = 0;

        (void)xTaskNotifyWait(0, 0xFFFFFFFFu, &notify_value, portMAX_DELAY);
        (void)notify_value;

        if (u560_time_lock() == 0) {
            if (g_ntp_enabled) {
                if (g_network_ready) {
                    if (g_restart_sntp || g_sync_requested) {
                        start_sntp = 1;
                        g_sync_requested = 0;
                        g_restart_sntp = 0;
                        g_sync_in_progress = 1;
                    }
                }
                if (!g_network_ready && g_sntp_running) {
                    stop_sntp = 1;
                }
            } else {
                if (g_sntp_running) {
                    stop_sntp = 1;
                }
                g_sync_in_progress = 0;
                g_sync_requested = 0;
                g_restart_sntp = 0;
            }

            if (g_force_persist) {
                persist_time = 1;
            }
            u560_time_unlock();
        }

        if (stop_sntp) {
            if (u560_time_schedule_sntp_control(0) == 0) {
                if (u560_time_lock() == 0) {
                    g_sntp_running = 0;
                    g_sync_in_progress = 0;
                    u560_time_unlock();
                }
                U560_TIME_LOG("sntp stopped");
            } else {
                U560_TIME_LOG("sntp stop schedule failed");
            }
        }
        if (start_sntp) {
            u560_time_load_servers();
        }
        if (start_sntp) {
            if (u560_time_schedule_sntp_control(1) == 0) {
                if (u560_time_lock() == 0) {
                    g_sntp_running = 1;
                    u560_time_unlock();
                }
                U560_TIME_LOG("sntp started servers=%u", (unsigned)g_ntp_server_count);
            } else {
                U560_TIME_LOG("sntp start schedule failed");
            }
        }
        if (persist_time) {
            if (u560_time_lock() == 0) {
                (void)u560_time_persist_locked();
                u560_time_unlock();
            }
        }
    }
}

int u560_system_time_local_to_utc(const u560_wall_clock_t *local_time, int timezone_hours, uint64_t *utc_sec_out)
{
    int64_t utc_value;
    uint64_t local_utc_sec;

    if (u560_time_wall_to_unix_utc(local_time, &local_utc_sec) != 0) return -1;
    utc_value = (int64_t)local_utc_sec - (int64_t)timezone_hours * 3600;
    if (utc_value < 0) return -1;
    *utc_sec_out = (uint64_t)utc_value;
    return 0;
}

int u560_system_time_utc_to_local(uint64_t utc_sec, int timezone_hours, u560_wall_clock_t *local_time_out)
{
    int64_t local_value = (int64_t)utc_sec + (int64_t)timezone_hours * 3600;

    if (local_time_out == NULL || local_value < 0) return -1;
    u560_time_unix_to_wall_utc((uint64_t)local_value, local_time_out);
    return 0;
}

int u560_system_time_init(void)
{
    if (g_initialized) return 0;

    g_time_lock = xSemaphoreCreateMutex();
    if (g_time_lock == NULL) return -1;

    u560_time_load_servers();
    if (u560_time_read_state() != 0) {
        g_base_utc_sec = u560_time_default_utc();
        g_last_persisted_utc_sec = g_base_utc_sec;
        g_last_ntp_utc_sec = 0;
        g_last_manual_utc_sec = 0;
        g_source = U560_TIME_SOURCE_DEFAULT;
        U560_TIME_LOG("init source=default utc=%lu", (unsigned long)g_base_utc_sec);
    } else {
        U560_TIME_LOG("init source=restored utc=%lu", (unsigned long)g_base_utc_sec);
    }
    g_base_tick = 0;
    g_force_persist = 0;
    g_initialized = 1;
    return 0;
}

int u560_system_time_start(void)
{
    if (!g_initialized && u560_system_time_init() != 0) return -1;
    if (g_time_task != NULL) return 0;
    if (xTaskCreate(u560_time_task_main, "time_svc", U560_TIME_TASK_STACK, NULL, U560_TIME_TASK_PRIO, &g_time_task) != pdPASS) {
        g_time_task = NULL;
        return -1;
    }
    u560_time_notify_task(U560_TIME_NOTIFY_CONTROL | U560_TIME_NOTIFY_PERSIST);
    return 0;
}

void u560_system_time_set_ntp_enabled(int enabled)
{
    uint8_t new_enabled;
    int notify_control = 0;

    if (!g_initialized) return;
    if (u560_time_lock() != 0) return;

    new_enabled = (uint8_t)(enabled ? 1 : 0);
    if (g_ntp_enabled != new_enabled) {
        g_ntp_enabled = new_enabled;
        if (g_ntp_enabled && g_network_ready) {
            g_sync_requested = 1;
            g_restart_sntp = 1;
            g_sync_in_progress = 1;
        } else if (!g_ntp_enabled) {
            g_sync_in_progress = 0;
            g_sync_requested = 0;
            g_restart_sntp = 0;
        }
        notify_control = 1;
        U560_TIME_LOG("ntp enabled=%u network_ready=%u", (unsigned)g_ntp_enabled, (unsigned)g_network_ready);
    }
    u560_time_unlock();
    if (notify_control) {
        u560_time_notify_task(U560_TIME_NOTIFY_CONTROL);
    }
}

void u560_system_time_notify_network_ready(int ready)
{
    uint8_t new_ready;

    if (!g_initialized) return;
    if (u560_time_lock() != 0) return;

    new_ready = (uint8_t)(ready ? 1 : 0);
    if (g_network_ready == new_ready) {
        u560_time_unlock();
        return;
    }

    g_network_ready = new_ready;
    if (g_network_ready) {
        if (g_ntp_enabled) {
            g_sync_requested = 1;
            g_restart_sntp = 1;
            g_sync_in_progress = 1;
        }
    } else {
        g_sync_in_progress = 0;
        g_sync_requested = 0;
        g_restart_sntp = 0;
    }
    u560_time_unlock();
    u560_time_notify_task(U560_TIME_NOTIFY_CONTROL);
    U560_TIME_LOG("network ready=%u ntp_enabled=%u", (unsigned)new_ready, (unsigned)g_ntp_enabled);
}

int u560_system_time_is_network_ready(void)
{
    return (int)g_network_ready;
}

void u560_system_time_request_ntp_sync(void)
{
    int notify_control = 0;

    if (!g_initialized) return;
    if (u560_time_lock() != 0) return;

    if (g_ntp_enabled && g_network_ready) {
        g_sync_requested = 1;
        g_restart_sntp = 1;
        g_sync_in_progress = 1;
        notify_control = 1;
    }
    u560_time_unlock();
    if (notify_control) {
        u560_time_notify_task(U560_TIME_NOTIFY_CONTROL);
    }
}

int u560_system_time_set_current_utc(uint64_t utc_sec, u560_time_source_t source)
{
    if (!g_initialized) return -1;
    if (u560_time_lock() != 0) return -1;

    u560_time_set_current_locked(utc_sec, source);
    u560_time_unlock();
    u560_time_notify_task(U560_TIME_NOTIFY_PERSIST);
    U560_TIME_LOG("set current source=%s utc=%lu", u560_time_source_name(source), (unsigned long)utc_sec);
    return 0;
}

void u560_system_time_request_persist(void)
{
    if (!g_initialized) return;
    if (u560_time_lock() != 0) return;

    g_force_persist = 1;
    u560_time_unlock();
    u560_time_notify_task(U560_TIME_NOTIFY_PERSIST);
}

int u560_system_time_flush_now(void)
{
    int result;

    if (!g_initialized) return -1;
    if (u560_time_lock() != 0) return -1;

    result = u560_time_persist_locked();
    u560_time_unlock();
    return result;
}

int u560_system_time_get_status(u560_system_time_status_t *status)
{
    if (!g_initialized || status == NULL) return -1;
    if (u560_time_lock() != 0) return -1;

    memset(status, 0, sizeof(*status));
    status->current_utc_sec = u560_time_current_utc_locked(xTaskGetTickCount());
    status->last_persisted_utc_sec = g_last_persisted_utc_sec;
    status->last_ntp_utc_sec = g_last_ntp_utc_sec;
    status->last_manual_utc_sec = g_last_manual_utc_sec;
    status->source = g_source;
    status->ntp_enabled = g_ntp_enabled;
    status->sync_in_progress = g_sync_in_progress;
    status->network_ready = g_network_ready;
    status->sntp_running = g_sntp_running;

    u560_time_unlock();
    return 0;
}

void u560_system_time_apply_sntp( uint32_t utc_sec )
{
    u560_wall_clock_t xBeijing;

    if( !g_initialized || ( u560_time_lock() != 0 ) )
    {
        return;
    }

    u560_time_set_current_locked( ( uint64_t ) utc_sec, U560_TIME_SOURCE_NTP );
    g_sntp_running = sntp_enabled() ? 1u : 0u;
    /* Keep polling at SNTP_UPDATE_DELAY while the network is ready. */
    u560_time_unlock();
    u560_time_notify_task( U560_TIME_NOTIFY_PERSIST );
    ( void ) u560_system_time_utc_to_local( ( uint64_t ) utc_sec, 8, &xBeijing );
    U560_TIME_LOG( "sntp applied utc=%lu beijing=%04d-%02d-%02d %02d:%02d:%02d (UTC+08:00)",
                   ( unsigned long ) utc_sec, xBeijing.year, xBeijing.month, xBeijing.day,
                   xBeijing.hour, xBeijing.minute, xBeijing.second );
}

void u560_system_time_export_sntp(uint32_t *sec, uint32_t *usec)
{
    if (sec == NULL || usec == NULL || !g_initialized) return;
    if (u560_time_lock() != 0) return;

    *sec = (uint32_t)u560_time_current_utc_locked(xTaskGetTickCount());
    *usec = 0;
    u560_time_unlock();
}
