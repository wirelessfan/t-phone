/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bw_ota.c
Description : OTA package staging and installation requests.
History:
***************************************************************************/

#include "recovery_crypto.h"
#include "mod_updater_sha256.h"
/* Shared OTA package, online upgrade and reboot implementation. */
#include "bw_ota.h"
#include "ap_version.h"
#include "ap_version_autogen.h"
#include "nand_lfs_port.h"
#include "soc_reset.h"
#include "FreeRTOS.h"
#include "task.h"
#include "basic_io.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef U560_AP_MEMORY_LAYOUT_HYPERRAM
#define U560_AP_MEMORY_LAYOUT_HYPERRAM 0
#endif

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
#include "spi_nor_flash.h"
#endif

#include "u560_mod.h"
#define MIFI_OTA_LOG(...) u560_log_printf(U560_LOG_OTA, U560_LOG_INFO, __VA_ARGS__)
#define MIFI_OTA_UPLOAD_LOG_STEP   (64U * 1024U)
#define MIFI_OTA_ONLINE_TASK_STACK (configMINIMAL_STACK_SIZE * 16U)
#define ROUTER_REBOOT_TASK_STACK   (configMINIMAL_STACK_SIZE*4U)

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
extern NORFLASH_DEF_PTR norflash_default;

static uint8_t s_ota_sector_buf[FLASH_SECTOR_SIZE] __attribute__((aligned(64)));
#endif

#if ( ENABLE_U560_OTA_HTTP == 1 )
static mifi_ota_http_state_t s_ota_http_state;
static volatile uint8_t s_ota_http_check_task_running;
static volatile uint8_t s_ota_local_upload_active;

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
typedef struct {
    ota_header_t header;
    uint32_t header_bytes;
    uint32_t written_bytes;
    uint32_t package_size;
    uint32_t next_log_bytes;
    uint8_t flash_started;
} mifi_ota_http_stream_t;

static mifi_ota_http_stream_t s_ota_http_stream;
static volatile uint8_t s_ota_http_task_running;
#endif

int mifi_ota_http_is_busy(void)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
    return (s_ota_http_check_task_running != 0u) || (s_ota_http_task_running != 0u);
#else
    return 0;
#endif
}

void mifi_ota_local_upload_set_active(uint8_t active)
{
    s_ota_local_upload_active = active;
}
#endif

static void (*pxBeforeReboot)(void);

void u560_ota_before_reboot(void (*hook)(void))
{
    pxBeforeReboot = hook;
}

static void reboot_task(void *arg)
{
    if (pxBeforeReboot != NULL) {
        pxBeforeReboot();
    }
    if ((arg != NULL) && (cp_rwnv_data_erase() != 0))
    {
        io_printf("Factory reset: CP RWNV erase failed\r\n");
    }
    /* Give the HTTP response time to be sent back to the browser */
    vTaskDelay(pdMS_TO_TICKS(500));
    reset_mode_set(RESET_TO_NORMAL);
    /* unreachable */
    for (;;) { vTaskDelay(portMAX_DELAY); }
}

int mifi_cgi_schedule_reboot(void)
{
    return xTaskCreate(reboot_task, "reboot", ROUTER_REBOOT_TASK_STACK, NULL, tskIDLE_PRIORITY + 1, NULL) == pdPASS ? 0 : -1;
}

int mifi_ota_schedule_factory_reset(void)
{
    return xTaskCreate(reboot_task, "reset", ROUTER_REBOOT_TASK_STACK, (void *)1, tskIDLE_PRIORITY + 1, NULL) == pdPASS ? 0 : -1;
}

static void mifi_ota_set_err(char *err, size_t err_sz, const char *msg)
{
    if ((err == NULL) || (err_sz == 0U)) return;
    snprintf(err, err_sz, "%s", (msg != NULL) ? msg : "unknown");
}

#if ( ENABLE_U560_OTA_HTTP == 1 ) && ( U560_AP_MEMORY_LAYOUT_HYPERRAM == 1 )
static int mifi_ota_firmware_type_is_diff(const char *firmware_type)
{
    return (firmware_type != NULL) &&
           ((strcmp(firmware_type, "diff") == 0) ||
            (strcmp(firmware_type, "incremental") == 0));
}
#endif

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
static uint32_t mifi_ota_crc32(const void *data, uint32_t len, uint32_t seed)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = seed ^ 0xFFFFFFFFU;

    while (len-- != 0U) {
        uint32_t i;
        crc ^= *p++;
        for (i = 0; i < 8U; i++) {
            uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }

    return crc ^ 0xFFFFFFFFU;
}

static int mifi_ota_parse_version(const char *text, uint32_t out[3])
{
    const char *p = text;
    char *end;
    int i;

    if ((text == NULL) || (out == NULL)) return -1;
    while ((*p != '\0') && ((*p < '0') || (*p > '9'))) p++;
    for (i = 0; i < 3; i++) {
        if ((*p < '0') || (*p > '9')) return -1;
        out[i] = (uint32_t)strtoul(p, &end, 10);
        if (end == p) return -1;
        p = end;
        if (i < 2) {
            if (*p != '.') return -1;
            p++;
        }
    }
    return 0;
}

static int mifi_ota_version_newer(const ota_header_t *header)
{
    uint32_t cur[3];

    if (mifi_ota_parse_version(AP_VERSION, cur) != 0) return 0;
    if (header->version_major != cur[0]) return header->version_major > cur[0];
    if (header->version_minor != cur[1]) return header->version_minor > cur[1];
    return header->version_patch > cur[2];
}

static int mifi_ota_flash_read(uint32_t addr, void *buf, uint32_t len)
{
    int32_t ret;

    if ((buf == NULL) || (len == 0U) || (addr > NOR_FLASH_SIZE) ||
        (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    ret = nor_lfs_quad_dma_read(addr, buf, len);
    return (ret == (int32_t)len) ? 0 : -1;
}

int u560_ota_result(uint32_t *state, uint32_t *cause)
{
    ota_boot_flag_t flag;
    if (!state || !cause) {
        return -1;
    }
    if (mifi_ota_flash_read(OTA_FLAG_OFFSET, &flag, sizeof(flag)) != 0 ||
        memcmp(flag.magic, OTA_MAGIC, OTA_MAGIC_SIZE) != 0) {
        if (mifi_ota_flash_read(OTA_FLAG_BACKUP_OFFSET, &flag, sizeof(flag)) != 0 ||
            memcmp(flag.magic, OTA_MAGIC, OTA_MAGIC_SIZE) != 0) {
            return -1;
        }
    }
    *state = flag.ota_state;
    *cause = flag.fail_cause;
    return 0;
}

static int mifi_ota_flash_erase(uint32_t addr, uint32_t len)
{
    uint32_t erase_addr;
    uint32_t erase_end;
    int32_t ret;

    if ((len == 0U) || (addr > NOR_FLASH_SIZE) || (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    erase_addr = addr & ~(FLASH_SECTOR_SIZE - 1U);
    erase_end = (addr + len + FLASH_SECTOR_SIZE - 1U) & ~(FLASH_SECTOR_SIZE - 1U);
    if (nor_lfs_flash_lock() != 0) {
        return -1;
    }
    ret = norflash_erase(norflash_default, erase_addr, erase_end - erase_addr);
    nor_lfs_flash_unlock();
    return (ret > 0) ? 0 : -1;
}

static int mifi_ota_flash_write(uint32_t addr, const void *buf, uint32_t len)
{
    int32_t ret;

    if ((buf == NULL) || (len == 0U) || (addr > NOR_FLASH_SIZE) ||
        (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    ret = nor_lfs_quad_dma_write(addr, buf, len);
    return (ret == (int32_t)len) ? 0 : -1;
}

static int mifi_ota_package_range_invalid(uint32_t offset, uint32_t size,
                                          uint32_t package_size)
{
    return (offset < OTA_HEADER_SIZE) ||
           (size == 0U) ||
           (offset > package_size) ||
           (size > (package_size - offset));
}

static int mifi_ota_package_range_overlap(uint32_t offset_a, uint32_t size_a,
                                          uint32_t offset_b, uint32_t size_b)
{
    uint32_t end_a = offset_a + size_a;
    uint32_t end_b = offset_b + size_b;

    return (offset_a < end_b) && (offset_b < end_a);
}

static int mifi_ota_validate_package_ranges(const ota_header_t *header,
                                            char *err, size_t err_sz)
{
    uint32_t i;

    if (mifi_ota_package_range_invalid(header->updater_offset,
                                       header->updater_size,
                                       header->package_size)) {
        snprintf(err, err_sz, "updater range invalid");
        return -1;
    }
    if (((OTA_PACKAGE_OFFSET + header->updater_offset) & 0xFU) != 0U) {
        snprintf(err, err_sz, "updater align invalid");
        return -1;
    }

    if (header->sign_enable != 0U) {
        if (mifi_ota_package_range_invalid(header->sign_offset,
                                           header->sign_size,
                                           header->package_size) ||
            (header->sign_offset < (header->updater_offset + header->updater_size))) {
            snprintf(err, err_sz, "sign range invalid");
            return -1;
        }
    }

    for (i = 0U; i < OTA_PARTITION_COUNT; i++) {
        const ota_partition_info_t *info = &header->partitions[i];

        if ((info->offset == 0U) && (info->size == 0U)) {
            continue;
        }
        if (i == OTA_PART_AP_ROOTFS || mifi_ota_package_range_invalid(info->offset, info->size,
                                           header->package_size) ||
            (info->size > OTA_DIFF_MAX_SIZE) ||
            mifi_ota_package_range_overlap(info->offset, info->size,
                                           header->updater_offset,
                                           header->updater_size)) {
            snprintf(err, err_sz, "partition range invalid");
            return -1;
        }
        if ((header->sign_enable != 0U) &&
            mifi_ota_package_range_overlap(info->offset, info->size,
                                           header->sign_offset,
                                           header->sign_size)) {
            snprintf(err, err_sz, "partition range invalid");
            return -1;
        }
    }

    return 0;
}

static int mifi_ota_validate_header_data(ota_header_t *header, uint32_t file_size,
                                         char *err, size_t err_sz)
{
    uint32_t saved_crc;
    uint32_t crc;

    if (memcmp(header->magic, OTA_MAGIC, OTA_MAGIC_SIZE) != 0) {
        snprintf(err, err_sz, "magic invalid");
        return -1;
    }
    if (file_size == 0U) {
        file_size = header->package_size;
    }
    if ((header->package_size < OTA_HEADER_SIZE) ||
        (header->package_size > OTA_PACKAGE_MAX_SIZE) ||
        (header->package_size != file_size)) {
        snprintf(err, err_sz, "package size invalid");
        return -1;
    }
    if (!mifi_ota_version_newer(header)) {
        snprintf(err, err_sz, "version not newer");
        return -1;
    }

    saved_crc = header->header_crc;
    header->header_crc = 0U;
    crc = mifi_ota_crc32(header, OTA_HEADER_SIZE, 0U);
    header->header_crc = saved_crc;
    if (crc != saved_crc) {
        snprintf(err, err_sz, "header crc invalid");
        return -1;
    }
    if (mifi_ota_validate_package_ranges(header, err, err_sz) != 0) {
        return -1;
    }

    return 0;
}

static int ota_flash_hash_matches(uint32_t offset, uint32_t size, const uint8_t expected[32])
{
    uint8_t chunk[512], digest[32];
    recovery_sha256_ctx_t hash;
    recovery_sha256_init(&hash);
    for (uint32_t pos = 0; pos < size;) {
        uint32_t len = size - pos;
        if (len > sizeof(chunk)) {
            len = sizeof(chunk);
        }
        if (mifi_ota_flash_read(OTA_PACKAGE_OFFSET + offset + pos, chunk, len) != 0) {
            recovery_sha256_final(&hash, digest);
            return 0;
        }
        recovery_sha256_update(&hash, chunk, len);
        pos += len;
    }
    recovery_sha256_final(&hash, digest);
    return recovery_sha256_equal(digest, expected);
}

static int mifi_ota_validate_header(ota_header_t *header, uint32_t file_size,
                                    char *err, size_t err_sz)
{
    if (mifi_ota_flash_read(OTA_PACKAGE_OFFSET, header, sizeof(*header)) != 0) {
        snprintf(err, err_sz, "read failed");
        return -1;
    }
    if (mifi_ota_validate_header_data(header, file_size, err, err_sz) != 0) {
        return -1;
    }
    uint8_t digest[32], signature[64];
    recovery_sha256_ctx_t hash;
    if (header->sign_enable != 1U || header->sign_size != sizeof(signature) ||
        mifi_ota_flash_read(OTA_PACKAGE_OFFSET + header->sign_offset, signature, sizeof(signature)) != 0) {
        mifi_ota_set_err(err, err_sz, "signature missing");
        return -1;
    }
    recovery_sha256_init(&hash);
    recovery_sha256_update(&hash, header, sizeof(*header));
    recovery_sha256_final(&hash, digest);
    if (recovery_ecdsa_verify(digest, signature, sizeof(signature)) != 0) {
        mifi_ota_set_err(err, err_sz, "signature invalid");
        return -1;
    }
    /* The legacy signed header does not cover the executable updater bytes. */
    if (!ota_flash_hash_matches(header->updater_offset, header->updater_size, ucTrustedUpdaterHash)) {
        mifi_ota_set_err(err, err_sz, "updater does not match installed AP");
        return -1;
    }
    for (unsigned i = 0; i < OTA_PARTITION_COUNT; i++) {
        const ota_partition_info_t *part = &header->partitions[i];
        if (part->size && !ota_flash_hash_matches(part->offset, part->size, part->ota_sha)) {
            mifi_ota_set_err(err, err_sz, "partition payload invalid");
            return -1;
        }
    }
    return 0;
}

static void mifi_ota_package_invalidate(void)
{
    if (mifi_ota_flash_erase(OTA_PACKAGE_OFFSET, FLASH_SECTOR_SIZE) != 0) {
        MIFI_OTA_LOG("package invalidate failed");
    }
}

static int mifi_ota_flag_write_one(uint32_t addr, const ota_boot_flag_t *flag)
{
    ota_boot_flag_t check;
    int ok;

    memset(s_ota_sector_buf, 0xFF, sizeof(s_ota_sector_buf));
    memcpy(s_ota_sector_buf, flag, sizeof(*flag));
    if (mifi_ota_flash_erase(addr, OTA_FLAG_SIZE) != 0) return -1;
    if (mifi_ota_flash_write(addr, s_ota_sector_buf, OTA_FLAG_SIZE) != 0) return -1;
    if (mifi_ota_flash_read(addr, &check, sizeof(check)) != 0) return -1;
    ok = (memcmp(&check, flag, sizeof(*flag)) == 0);
    MIFI_OTA_LOG("flag 0x%08lx check mode=%lu part=0x%08lx %s\r\n",
              (unsigned long)addr,
              (unsigned long)check.mode,
              (unsigned long)check.curr_partition,
              ok ? "ok" : "mismatch");
    return ok ? 0 : -1;
}

static int mifi_ota_flag_write_with_backup(const ota_boot_flag_t *flag)
{
    if (mifi_ota_flag_write_one(OTA_FLAG_OFFSET, flag) != 0) return -1;
    return mifi_ota_flag_write_one(OTA_FLAG_BACKUP_OFFSET, flag);
}
#endif

int mifi_ota_package_begin(uint32_t package_size, char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    mifi_ota_set_err(err, err_sz, "ota flash unsupported");
    return -1;
#else
    uint32_t erase_len;

    if ((package_size < OTA_HEADER_SIZE) || (package_size > OTA_PACKAGE_MAX_SIZE)) {
        mifi_ota_set_err(err, err_sz, "package size invalid");
        return -1;
    }

    erase_len = (package_size + FLASH_SECTOR_SIZE - 1U) & ~(FLASH_SECTOR_SIZE - 1U);
    if (mifi_ota_flash_erase(OTA_PACKAGE_OFFSET, erase_len) != 0) {
        mifi_ota_set_err(err, err_sz, "erase failed");
        return -1;
    }

    MIFI_OTA_LOG("package begin offset=0x%08lx erase=%lu size=%lu max=%lu",
                 (unsigned long)OTA_PACKAGE_OFFSET,
                 (unsigned long)erase_len,
                 (unsigned long)package_size,
                 (unsigned long)OTA_PACKAGE_MAX_SIZE);
    return 0;
#endif
}

int mifi_ota_package_write(uint32_t offset, const void *data, uint32_t len,
                           char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    mifi_ota_set_err(err, err_sz, "ota flash unsupported");
    return -1;
#else
    if ((data == NULL) || (len == 0U) ||
        (offset > OTA_PACKAGE_MAX_SIZE) ||
        (len > (OTA_PACKAGE_MAX_SIZE - offset))) {
        mifi_ota_set_err(err, err_sz, "package range invalid");
        return -1;
    }
    if (mifi_ota_flash_write(OTA_PACKAGE_OFFSET + offset, data, len) != 0) {
        mifi_ota_set_err(err, err_sz, "write failed");
        return -1;
    }
    return 0;
#endif
}

int mifi_ota_package_finish(uint32_t package_size, ota_header_t *out_header,
                            char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    mifi_ota_set_err(err, err_sz, "ota flash unsupported");
    return -1;
#else
    ota_header_t *target = out_header;

    if (target == NULL) {
        mifi_ota_set_err(err, err_sz, "header output invalid");
        return -1;
    }
    if (mifi_ota_validate_header(target, package_size, err, err_sz) != 0) {
        return -1;
    }
    MIFI_OTA_LOG("package finish ok size=%lu version=%lu.%lu.%lu",
                 (unsigned long)target->package_size,
                 (unsigned long)target->version_major,
                 (unsigned long)target->version_minor,
                 (unsigned long)target->version_patch);
    return 0;
#endif
}

int mifi_ota_start_from_staged_package(ota_header_t *out_header,
                                       char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    mifi_ota_set_err(err, err_sz, "ota flash unsupported");
    return -1;
#else
    ota_boot_flag_t flag;
    ota_header_t *target = out_header;

    if (target == NULL) {
        mifi_ota_set_err(err, err_sz, "header output invalid");
        return -1;
    }
    if (mifi_ota_validate_header(target, 0U, err, err_sz) != 0) {
        return -1;
    }

    memset(&flag, 0, sizeof(flag));
    memcpy(flag.magic, OTA_MAGIC, OTA_MAGIC_SIZE);
    flag.mode = OTA_MODE_OTA;
    flag.updater_addr = OTA_PACKAGE_OFFSET + target->updater_offset;
    flag.updater_size = target->updater_size;
    flag.curr_partition = OTA_PART_NONE;
    flag.curr_image_state = OTA_IMAGE_UNKNOWN;
    flag.ota_state = OTA_STATE_UNKNOWN;
    flag.fail_cause = OTA_FAIL_NONE;
    flag.recovery_retry_count = 0U;

    if (mifi_ota_flag_write_with_backup(&flag) != 0) {
        mifi_ota_set_err(err, err_sz, "flag write failed");
        return -1;
    }

    MIFI_OTA_LOG("start ok flag=0x%08lx backup=0x%08lx mode=%lu updater=0x%08lx size=%lu",
                 (unsigned long)OTA_FLAG_OFFSET,
                 (unsigned long)OTA_FLAG_BACKUP_OFFSET,
                 (unsigned long)flag.mode,
                 (unsigned long)flag.updater_addr,
                 (unsigned long)flag.updater_size);
    return mifi_cgi_schedule_reboot();
#endif
}

#if ( ENABLE_U560_OTA_HTTP == 1 )
const char *mifi_ota_http_stage_name(mifi_ota_http_stage_t stage)
{
    switch (stage) {
        case MIFI_OTA_HTTP_IDLE: return "idle";
        case MIFI_OTA_HTTP_CHECKING: return "checking";
        case MIFI_OTA_HTTP_DOWNLOADING: return "downloading";
        case MIFI_OTA_HTTP_VALIDATING: return "validating";
        case MIFI_OTA_HTTP_STAGED: return "staged";
        case MIFI_OTA_HTTP_REBOOTING: return "rebooting";
        case MIFI_OTA_HTTP_FAILED: return "failed";
        default: return "unknown";
    }
}

void mifi_ota_http_get_state(mifi_ota_http_state_t *out_state)
{
    if (out_state != NULL) {
        memcpy(out_state, &s_ota_http_state, sizeof(*out_state));
    }
}

static void mifi_ota_http_fail(char *err, size_t err_sz,
                               int rc, const char *msg)
{
    const char *reason = (msg != NULL) ? msg : "unknown";

    if (reason != err) {
        mifi_ota_set_err(err, err_sz, reason);
    }
    s_ota_http_state.stage = MIFI_OTA_HTTP_FAILED;
    s_ota_http_state.last_rc = rc;
    if (reason != s_ota_http_state.error) {
        snprintf(s_ota_http_state.error,
                 sizeof(s_ota_http_state.error),
                 "%s",
                 reason);
    }
}

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
static int mifi_ota_http_stream_fail(mifi_ota_http_stream_t *stream,
                                     int rc, const char *msg)
{
    (void)stream;
    s_ota_http_state.last_rc = rc;
    if (msg != s_ota_http_state.error) {
        snprintf(s_ota_http_state.error,
                 sizeof(s_ota_http_state.error),
                 "%s",
                 (msg != NULL) ? msg : "unknown");
    }
    return -1;
}

static int mifi_ota_http_flash_chunk_cb(const uint8_t *data, uint32_t len,
                                        void *user)
{
    mifi_ota_http_stream_t *stream = (mifi_ota_http_stream_t *)user;

    if ((stream == NULL) || ((data == NULL) && (len != 0U))) {
        return -1;
    }

    while (len != 0U) {
        if (stream->header_bytes < OTA_HEADER_SIZE) {
            uint32_t copy_len = OTA_HEADER_SIZE - stream->header_bytes;

            if (copy_len > len) {
                copy_len = len;
            }
            memcpy((uint8_t *)&stream->header + stream->header_bytes,
                   data,
                   copy_len);
            stream->header_bytes += copy_len;
            data += copy_len;
            len -= copy_len;

            if (stream->header_bytes < OTA_HEADER_SIZE) {
                continue;
            }

            stream->package_size = stream->header.package_size;
            if (mifi_ota_validate_header_data(&stream->header,
                                              stream->package_size,
                                              s_ota_http_state.error,
                                              sizeof(s_ota_http_state.error)) != 0) {
                return mifi_ota_http_stream_fail(stream, -1, s_ota_http_state.error);
            }
            if (mifi_ota_package_begin(stream->package_size,
                                       s_ota_http_state.error,
                                       sizeof(s_ota_http_state.error)) != 0) {
                return mifi_ota_http_stream_fail(stream, -1, s_ota_http_state.error);
            }
            stream->flash_started = 1U;
            if (mifi_ota_package_write(0U,
                                       &stream->header,
                                       OTA_HEADER_SIZE,
                                       s_ota_http_state.error,
                                       sizeof(s_ota_http_state.error)) != 0) {
                return mifi_ota_http_stream_fail(stream, -1, s_ota_http_state.error);
            }
            stream->written_bytes = OTA_HEADER_SIZE;
            stream->next_log_bytes = MIFI_OTA_UPLOAD_LOG_STEP;
            s_ota_http_state.bytes = stream->written_bytes;
            s_ota_http_state.total = stream->package_size;
            MIFI_OTA_LOG("http stream header ok size=%lu version=%lu.%lu.%lu",
                         (unsigned long)stream->package_size,
                         (unsigned long)stream->header.version_major,
                         (unsigned long)stream->header.version_minor,
                         (unsigned long)stream->header.version_patch);
            continue;
        }

        if ((stream->written_bytes > stream->package_size) ||
            (len > (stream->package_size - stream->written_bytes))) {
            return mifi_ota_http_stream_fail(stream, -1, "package size overflow");
        }
        MIFI_OTA_LOG("http chunk write begin offset=%lu len=%lu",
                     (unsigned long)stream->written_bytes,
                     (unsigned long)len);
        if (mifi_ota_package_write(stream->written_bytes,
                                   data,
                                   len,
                                   s_ota_http_state.error,
                                   sizeof(s_ota_http_state.error)) != 0) {
            return mifi_ota_http_stream_fail(stream, -1, s_ota_http_state.error);
        }
        stream->written_bytes += len;
        s_ota_http_state.bytes = stream->written_bytes;
        MIFI_OTA_LOG("http chunk write done written=%lu total=%lu",
                     (unsigned long)stream->written_bytes,
                     (unsigned long)stream->package_size);
        if ((stream->written_bytes >= stream->next_log_bytes) ||
            (stream->written_bytes == stream->package_size)) {
            MIFI_OTA_LOG("http stream progress written=%lu total=%lu",
                         (unsigned long)stream->written_bytes,
                         (unsigned long)stream->package_size);
            stream->next_log_bytes =
                stream->written_bytes + MIFI_OTA_UPLOAD_LOG_STEP;
        }
        data += len;
        len = 0U;
    }

    return 0;
}
#endif

int mifi_ota_http_download_to_flash(const ota_http_update_info_t *update_info,
                                    ota_header_t *out_header,
                                    char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    (void)update_info;
    (void)out_header;
    mifi_ota_set_err(err, err_sz, "ota http flash unsupported");
    return -1;
#else
    mifi_ota_http_stream_t *stream = &s_ota_http_stream;
    uint32_t total = 0U;
    char reason[64];
    int rc;

    if ((update_info == NULL) || (out_header == NULL)) {
        mifi_ota_http_fail(err, err_sz, -1, "bad parameter");
        return -1;
    }
    if ((update_info->update == 0U) ||
        (update_info->firmware_url[0] == '\0')) {
        mifi_ota_set_err(err, err_sz, "no update");
        return 1;
    }
    if (!mifi_ota_firmware_type_is_diff(update_info->firmware_type)) {
        mifi_ota_http_fail(err, err_sz, -1, "only diff package is supported");
        return -1;
    }

    memset(stream, 0, sizeof(*stream));
    memset(&s_ota_http_state, 0, sizeof(s_ota_http_state));
    s_ota_http_state.stage = MIFI_OTA_HTTP_DOWNLOADING;
    snprintf(s_ota_http_state.firmware_type,
             sizeof(s_ota_http_state.firmware_type),
             "%s",
             update_info->firmware_type);

    rc = ota_http_download_update_stream(update_info,
                                         mifi_ota_http_flash_chunk_cb,
                                         stream,
                                         &total,
                                         NULL);
    if (rc != OTA_HTTP_OK) {
        if (stream->flash_started != 0U) {
            mifi_ota_package_invalidate();
        }
        if ((rc == OTA_HTTP_ERR_ABORTED) && (s_ota_http_state.error[0] != '\0')) {
            mifi_ota_http_fail(err,
                               err_sz,
                               s_ota_http_state.last_rc,
                               s_ota_http_state.error);
        } else {
            snprintf(reason,
                     sizeof(reason),
                     "download rc=%d (%s)",
                     rc,
                     ota_http_errstr(rc));
            mifi_ota_http_fail(err, err_sz, rc, reason);
        }
        MIFI_OTA_LOG("http stream fail %s", (err != NULL) ? err : "unknown");
        return -1;
    }

    if ((stream->flash_started == 0U) ||
        (stream->header_bytes != OTA_HEADER_SIZE) ||
        (total != stream->package_size) ||
        (stream->written_bytes != stream->package_size)) {
        if (stream->flash_started != 0U) {
            mifi_ota_package_invalidate();
        }
        mifi_ota_http_fail(err, err_sz, -1, "download size mismatch");
        return -1;
    }

    s_ota_http_state.stage = MIFI_OTA_HTTP_VALIDATING;
    rc = mifi_ota_package_finish(stream->package_size,
                                 out_header,
                                 err,
                                 err_sz);
    if (rc != 0) {
        mifi_ota_package_invalidate();
        mifi_ota_http_fail(err,
                           err_sz,
                           rc,
                           (err != NULL) ? err : "package validate failed");
        MIFI_OTA_LOG("http stream validate fail %s",
                     (err != NULL) ? err : "unknown");
        return -1;
    }

    s_ota_http_state.stage = MIFI_OTA_HTTP_STAGED;
    s_ota_http_state.bytes = stream->written_bytes;
    s_ota_http_state.total = stream->package_size;
    s_ota_http_state.last_rc = 0;
    s_ota_http_state.error[0] = '\0';
    MIFI_OTA_LOG("http stream staged total=%lu",
                 (unsigned long)stream->package_size);
    return 0;
#endif
}

int mifi_ota_http_upgrade_default(ota_header_t *out_header,
                                  char *err, size_t err_sz)
{
    const ota_http_update_info_t *target_info;
    ota_header_t *header = out_header;
    char reason[64];
    int rc;

    if (header == NULL) {
        mifi_ota_http_fail(err, err_sz, -1, "header output invalid");
        return -1;
    }
    memset(&s_ota_http_state, 0, sizeof(s_ota_http_state));
    s_ota_http_state.stage = MIFI_OTA_HTTP_CHECKING;

    MIFI_OTA_LOG("http upgrade check");
    rc = ota_http_check_update_default_cached();
    if (rc != OTA_HTTP_OK) {
        snprintf(reason,
                 sizeof(reason),
                 "check rc=%d (%s)",
                 rc,
                 ota_http_errstr(rc));
        mifi_ota_http_fail(err, err_sz, rc, reason);
        MIFI_OTA_LOG("http upgrade check fail %s", (err != NULL) ? err : "unknown");
        return -1;
    }
    target_info = ota_http_get_last_update_info();
    if (target_info == NULL) {
        mifi_ota_http_fail(err, err_sz, -1, "missing cached update info");
        return -1;
    }

    if (target_info->update == 0U) {
        mifi_ota_set_err(err, err_sz, "no update");
        s_ota_http_state.stage = MIFI_OTA_HTTP_IDLE;
        s_ota_http_state.last_rc = 1;
        MIFI_OTA_LOG("http upgrade no update latest=%s type=%s",
                     target_info->latest_version[0] ? target_info->latest_version : "-",
                     target_info->firmware_type[0] ? target_info->firmware_type : "-");
        return 1;
    }
    if (target_info->firmware_url[0] == '\0') {
        mifi_ota_http_fail(err, err_sz, -1, "missing firmware_url");
        return -1;
    }
    rc = mifi_ota_http_download_to_flash(target_info,
                                         header,
                                         err,
                                         err_sz);
    if (rc != 0) {
        MIFI_OTA_LOG("http upgrade download fail %s",
                     (err != NULL) ? err : "unknown");
        return -1;
    }

    rc = mifi_ota_start_from_staged_package(header, err, err_sz);
    if (rc != 0) {
        mifi_ota_http_fail(err,
                           err_sz,
                           rc,
                           (err != NULL) ? err : "start failed");
        MIFI_OTA_LOG("http upgrade start fail %s",
                     (err != NULL) ? err : "unknown");
        return -1;
    }

    s_ota_http_state.stage = MIFI_OTA_HTTP_REBOOTING;
    MIFI_OTA_LOG("http upgrade ok total=%lu",
                 (unsigned long)s_ota_http_state.bytes);
    return 0;
}

#if (U560_AP_MEMORY_LAYOUT_HYPERRAM == 1)
static void mifi_ota_http_check_task(void *arg)
{
    const ota_http_update_info_t *info;
    char err[64];
    int rc;

    (void)arg;
    rc = ota_http_check_update_default_cached();
    if (rc != OTA_HTTP_OK) {
        snprintf(err, sizeof(err), "check rc=%d (%s)", rc, ota_http_errstr(rc));
        mifi_ota_http_fail(err, sizeof(err), rc, err);
        goto out;
    }

    info = ota_http_get_last_update_info();
    if (info == NULL) {
        mifi_ota_http_fail(err, sizeof(err), -1, "missing check result");
        goto out;
    }

    s_ota_http_state.stage = MIFI_OTA_HTTP_IDLE;
    s_ota_http_state.last_rc = OTA_HTTP_OK;
    s_ota_http_state.error[0] = '\0';
    snprintf(s_ota_http_state.firmware_type,
             sizeof(s_ota_http_state.firmware_type),
             "%s",
             info->firmware_type);

out:
    s_ota_http_check_task_running = 0u;
    vTaskDelete(NULL);
}

static void mifi_ota_http_online_task(void *arg)
{
    const ota_http_update_info_t *cached;
    ota_http_update_info_t update_info;
    ota_header_t header;
    char err[64];
    int rc;

    (void)arg;
    cached = ota_http_get_last_update_info();
    if (cached == NULL) {
        mifi_ota_http_fail(err, sizeof(err), -1, "missing cached update info");
        goto out;
    }
    memcpy(&update_info, cached, sizeof(update_info));

    rc = mifi_ota_http_download_to_flash(&update_info, &header, err, sizeof(err));
    if (rc != 0) {
        goto out;
    }

    rc = mifi_ota_start_from_staged_package(&header, err, sizeof(err));
    if (rc != 0) {
        mifi_ota_http_fail(err, sizeof(err), rc, err);
        goto out;
    }

    s_ota_http_state.stage = MIFI_OTA_HTTP_REBOOTING;
    s_ota_http_state.last_rc = 0;
    s_ota_http_state.error[0] = '\0';

out:
    s_ota_http_task_running = 0u;
    vTaskDelete(NULL);
}
#endif

int mifi_ota_http_check_start(char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    mifi_ota_set_err(err, err_sz, "ota http flash unsupported");
    return -1;
#else
    if (ota_http_get_default_cfg()->server_url[0] == '\0') {
        mifi_ota_set_err(err, err_sz, "OTA server not configured");
        return -1;
    }
    if ((s_ota_http_check_task_running != 0u) || (s_ota_http_task_running != 0u)) {
        mifi_ota_set_err(err, err_sz, "ota operation in progress");
        return -1;
    }
    if (s_ota_local_upload_active != 0u) {
        mifi_ota_set_err(err, err_sz, "local upload in progress");
        return -1;
    }

    memset(&s_ota_http_state, 0, sizeof(s_ota_http_state));
    s_ota_http_state.stage = MIFI_OTA_HTTP_CHECKING;
    s_ota_http_check_task_running = 1u;
    if (xTaskCreate(mifi_ota_http_check_task,
                    "ota_check",
                    MIFI_OTA_ONLINE_TASK_STACK,
                    NULL,
                    tskIDLE_PRIORITY + 1,
                    NULL) != pdPASS) {
        s_ota_http_check_task_running = 0u;
        mifi_ota_http_fail(err, err_sz, -1, "ota check task create failed");
        return -1;
    }
    return 0;
#endif
}

int mifi_ota_http_start_cached(char *err, size_t err_sz)
{
#if (U560_AP_MEMORY_LAYOUT_HYPERRAM != 1)
    mifi_ota_set_err(err, err_sz, "ota http flash unsupported");
    return -1;
#else
    const ota_http_update_info_t *info;
    int rc;

    if ((s_ota_http_check_task_running != 0u) || (s_ota_http_task_running != 0u)) {
        mifi_ota_set_err(err, err_sz, "ota operation in progress");
        return -1;
    }
    if (s_ota_local_upload_active != 0u) {
        mifi_ota_set_err(err, err_sz, "local upload in progress");
        return -1;
    }

    rc = ota_http_last_update_ready_to_download();
    if (rc != OTA_HTTP_OK) {
        mifi_ota_set_err(err, err_sz, (rc > 0) ? "no update" : ota_http_errstr(rc));
        return rc;
    }
    info = ota_http_get_last_update_info();
    if (info == NULL) {
        mifi_ota_set_err(err, err_sz, "missing cached update info");
        return -1;
    }

    memset(&s_ota_http_state, 0, sizeof(s_ota_http_state));
    s_ota_http_state.stage = MIFI_OTA_HTTP_DOWNLOADING;
    snprintf(s_ota_http_state.firmware_type,
             sizeof(s_ota_http_state.firmware_type),
             "%s",
             info->firmware_type);
    s_ota_http_task_running = 1u;
    if (xTaskCreate(mifi_ota_http_online_task,
                    "ota_http",
                    MIFI_OTA_ONLINE_TASK_STACK,
                    NULL,
                    tskIDLE_PRIORITY + 1,
                    NULL) != pdPASS) {
        s_ota_http_task_running = 0u;
        mifi_ota_http_fail(err, err_sz, -1, "ota task create failed");
        return -1;
    }
    return 0;
#endif
}
#endif /* ENABLE_U560_OTA_HTTP */

