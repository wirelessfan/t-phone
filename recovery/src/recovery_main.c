/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_main.c
Description : Recovery startup and firmware update processing.
History:
***************************************************************************/

#include "recovery_ota.h"
#include "recovery_crypto.h"
#include "recovery_flash.h"
#include "recovery_lz4.h"
#include "recovery_patch.h"

#include "FreeRTOS.h"
#include "task.h"
#include "basic_io.h"
#include "bsp_gic.h"
#include "bsp_uart.h"
#include "mem_share.h"
#include "soc_reset.h"

#include <string.h>

#define RECOVERY_TASK_STACK      (configMINIMAL_STACK_SIZE * 8U)
#define OTA_TYPE_DIFF            1U
#define OTA_SIGN_MAX_SIZE        128U
#define RECOVERY_FLAG_WRITE_FAILED (-1)

typedef struct
{
    const recovery_partition_t *part;
} old_reader_ctx_t;

static uint8_t s_image_buf[RECOVERY_MAX_IMAGE_SIZE] __attribute__((aligned(64), section(".recovery_work")));
static uint8_t s_backup_buf[OTA_BACKUP_MAX_SIZE] __attribute__((aligned(64), section(".recovery_work")));
static uint8_t s_diff_buf[OTA_DIFF_MAX_SIZE] __attribute__((aligned(64), section(".dma_uncached")));
static uint8_t s_sign_buf[OTA_SIGN_MAX_SIZE] __attribute__((aligned(64), section(".dma_uncached")));

static void recovery_invalidate_ap_vtickwatch(void)
{
    volatile vTickWatch *watch = &chip_get_vtickwatch_share()->ap;

    watch->watchDogMagicId = 0u;
    __asm volatile("dmb sy" ::: "memory");
}

static int old_image_read(uint32_t offset, uint8_t *buf, uint32_t len, void *ctx)
{
    old_reader_ctx_t *rctx = (old_reader_ctx_t *)ctx;

    if ((rctx == 0) || (rctx->part == 0) ||
        (offset > rctx->part->size) || (len > (rctx->part->size - offset))) {
        return -1;
    }

    return recovery_flash_read(rctx->part->offset + offset, buf, len);
}

static int header_crc_ok(ota_header_t *header)
{
    uint32_t saved = header->header_crc;
    uint32_t crc;

    header->header_crc = 0U;
    crc = recovery_crc32(header, OTA_HEADER_SIZE, 0U);
    header->header_crc = saved;
    return crc == saved;
}

static int package_read_region(uint32_t offset,
                               uint8_t *buf,
                               uint32_t len)
{
    return recovery_flash_read(OTA_PACKAGE_OFFSET + offset, buf, len);
}

static int sha256_buffer(const uint8_t *buf, uint32_t len, uint8_t out[32])
{
    recovery_sha256_ctx_t ctx;

    recovery_sha256_init(&ctx);
    recovery_sha256_update(&ctx, buf, len);
    recovery_sha256_final(&ctx, out);
    return 0;
}

static const char *image_state_name(uint32_t state)
{
    switch (state) {
    case OTA_IMAGE_UNKNOWN:
        return "unknown";
    case OTA_IMAGE_DONE:
        return "done";
    case OTA_IMAGE_UPGRADING_START:
        return "upgrading_start";
    case OTA_IMAGE_UPGRADING_SAVE:
        return "upgrading_save";
    case OTA_IMAGE_NV_DATA_ERASING:
        return "nv_data_erasing";
    default:
        return "invalid";
    }
}

static void recovery_log_image_state(uint32_t part_id, const recovery_partition_t *part,
                                     uint32_t state)
{
    io_printf("recovery: part %lu(%s) curr_image_state=%lu(%s)\r\n",
              (unsigned long)part_id,
              (part != 0) ? part->name : "-",
              (unsigned long)state,
              image_state_name(state));
}

static const char *fail_cause_name(int fail)
{
    switch (fail) {
    case OTA_FAIL_NONE:
        return "none";
    case OTA_FAIL_MAGIC_INVALID:
        return "magic_invalid";
    case OTA_FAIL_HEADER_CRC:
        return "header_crc";
    case OTA_FAIL_SIGN_VERIFY:
        return "sign_verify";
    case OTA_FAIL_PACKAGE_SIZE:
        return "package_size";
    case OTA_FAIL_DIFF_CHECK:
        return "diff_check";
    case OTA_FAIL_PATCH:
        return "patch";
    case OTA_FAIL_NEW_IMAGE_SHA:
        return "new_image_sha";
    case OTA_FAIL_FLASH_ERASE:
        return "flash_erase";
    case OTA_FAIL_FLASH_WRITE:
        return "flash_write";
    case OTA_FAIL_FLASH_VERIFY:
        return "flash_verify";
    case OTA_FAIL_RECOVERY_RETRY_EXCEEDED:
        return "recovery_retry_exceeded";
    case OTA_FAIL_BACKUP_SIZE:
        return "backup_size";
    case OTA_FAIL_BACKUP_COMPRESS:
        return "backup_compress";
    case OTA_FAIL_BACKUP_META_VERIFY:
        return "backup_meta_verify";
    case OTA_FAIL_BACKUP_READ:
        return "backup_read";
    case OTA_FAIL_BACKUP_DECOMPRESS:
        return "backup_decompress";
    case OTA_FAIL_BACKUP_IMAGE_SHA:
        return "backup_image_sha";
    case OTA_FAIL_UNKNOWN:
        return "unknown";
    default:
        return "invalid";
    }
}

static uint32_t align_up_u32(uint32_t value, uint32_t align)
{
    return (value + align - 1U) & ~(align - 1U);
}

static int package_range_invalid(uint32_t offset, uint32_t size,
                                 uint32_t package_size)
{
    return (offset < OTA_HEADER_SIZE) ||
           (size == 0U) ||
           (offset > package_size) ||
           (size > (package_size - offset));
}

static int package_range_overlap(uint32_t offset_a, uint32_t size_a,
                                 uint32_t offset_b, uint32_t size_b)
{
    uint32_t end_a = offset_a + size_a;
    uint32_t end_b = offset_b + size_b;

    return (offset_a < end_b) && (offset_b < end_a);
}

static int package_verify_header_signature(const ota_header_t *header)
{
    uint8_t hash[32];

    if (header->sign_enable != 1U) {
        return OTA_FAIL_SIGN_VERIFY;
    }
    if ((header->sign_size == 0U) ||
        (header->sign_size > OTA_SIGN_MAX_SIZE) ||
        package_range_invalid(header->sign_offset, header->sign_size,
                              header->package_size) ||
        (header->sign_offset < (header->updater_offset + header->updater_size))) {
        return OTA_FAIL_SIGN_VERIFY;
    }
    if (package_read_region(header->sign_offset, s_sign_buf,
                            header->sign_size) != 0) {
        return OTA_FAIL_SIGN_VERIFY;
    }

    (void)sha256_buffer((const uint8_t *)header, OTA_HEADER_SIZE, hash);
    return (recovery_ecdsa_verify(hash, s_sign_buf, header->sign_size) == 0) ?
           OTA_FAIL_NONE : OTA_FAIL_SIGN_VERIFY;
}

static int package_validate_ranges(const ota_header_t *header)
{
    uint32_t i;

    if (package_range_invalid(header->updater_offset, header->updater_size,
                              header->package_size)) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    if (((OTA_PACKAGE_OFFSET + header->updater_offset) & 0xFU) != 0U) {
        return OTA_FAIL_PACKAGE_SIZE;
    }

    if (header->sign_enable != 0U) {
        if ((header->sign_size == 0U) ||
            (header->sign_size > OTA_SIGN_MAX_SIZE) ||
            package_range_invalid(header->sign_offset, header->sign_size,
                                  header->package_size) ||
            (header->sign_offset < (header->updater_offset + header->updater_size))) {
            return OTA_FAIL_SIGN_VERIFY;
        }
    }

    for (i = 0U; i < OTA_PARTITION_COUNT; i++) {
        const ota_partition_info_t *info = &header->partitions[i];

        if ((info->offset == 0U) && (info->size == 0U)) {
            continue;
        }
        if (recovery_partition_find(i) == NULL || package_range_invalid(info->offset, info->size,
                                  header->package_size) ||
            (info->size > OTA_DIFF_MAX_SIZE) ||
            package_range_overlap(info->offset, info->size,
                                  header->updater_offset, header->updater_size)) {
            return OTA_FAIL_PACKAGE_SIZE;
        }
        if ((header->sign_enable != 0U) &&
            package_range_overlap(info->offset, info->size,
                                  header->sign_offset, header->sign_size)) {
            return OTA_FAIL_PACKAGE_SIZE;
        }
    }

    return OTA_FAIL_NONE;
}

static int package_read_header(ota_header_t *header)
{
    int fail;

    if (recovery_flash_read(OTA_PACKAGE_OFFSET, header, sizeof(*header)) != 0) {
        return OTA_FAIL_PACKAGE_SIZE;
    }

    if (memcmp(header->magic, OTA_MAGIC, OTA_MAGIC_SIZE) != 0) {
        return OTA_FAIL_MAGIC_INVALID;
    }
    if (header->ota_type != OTA_TYPE_DIFF) {
        return OTA_FAIL_UNKNOWN;
    }
    if ((header->package_size < OTA_HEADER_SIZE) ||
        (header->package_size > OTA_PACKAGE_MAX_SIZE)) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    if (!header_crc_ok(header)) {
        return OTA_FAIL_HEADER_CRC;
    }
    fail = package_validate_ranges(header);
    if (fail != OTA_FAIL_NONE) {
        return fail;
    }

    return package_verify_header_signature(header);
}

static int read_diff_payload(const ota_partition_info_t *info,
                             uint32_t package_size)
{
    if (package_range_invalid(info->offset, info->size, package_size) ||
        (info->size > OTA_DIFF_MAX_SIZE)) {
        return -1;
    }

    return recovery_flash_read(OTA_PACKAGE_OFFSET + info->offset,
                               s_diff_buf, info->size);
}

static int write_target_partition(const recovery_partition_t *part,
                                  const uint8_t *image,
                                  uint32_t image_len)
{
    uint8_t sha[32];

    if ((image_len == 0U) || (image_len > part->size)) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    if (recovery_flash_erase(part->offset, part->size) != 0) {
        return OTA_FAIL_FLASH_ERASE;
    }
    if (recovery_flash_write(part->offset, image, image_len) != 0) {
        return OTA_FAIL_FLASH_WRITE;
    }
    if (recovery_flash_sha256(part->offset, image_len, sha) != 0) {
        return OTA_FAIL_FLASH_VERIFY;
    }
    return OTA_FAIL_NONE;
}

static int backup_meta_crc_ok(ota_backup_meta_t *meta)
{
    uint32_t saved = meta->header_crc;
    uint32_t crc;

    meta->header_crc = 0U;
    crc = recovery_crc32(meta, sizeof(*meta), 0U);
    meta->header_crc = saved;
    return crc == saved;
}

static void backup_meta_fill(ota_backup_meta_t *meta,
                             uint32_t part_id,
                             uint32_t flags,
                             uint32_t image_len,
                             uint32_t stored_len,
                             const uint8_t image_sha[32])
{
    memset(meta, 0, sizeof(*meta));
    meta->magic = OTA_BACKUP_META_MAGIC;
    meta->version = OTA_BACKUP_META_VERSION;
    meta->flags = flags;
    meta->part_id = part_id;
    meta->image_size = image_len;
    meta->stored_size = stored_len;
    memcpy(meta->image_sha, image_sha, sizeof(meta->image_sha));
    meta->header_crc = 0U;
    meta->header_crc = recovery_crc32(meta, sizeof(*meta), 0U);
}

static int save_backup_image(uint32_t part_id,
                             const uint8_t *image,
                             uint32_t image_len,
                             uint32_t package_size,
                             const uint8_t image_sha[32])
{
    ota_backup_meta_t meta;
    ota_backup_meta_t check;
    uint32_t backup_offset;
    uint32_t backup_cap;
    uint32_t data_cap;
    uint32_t flags = 0U;
    uint32_t stored_len = image_len;
    uint32_t total_len;
    uint8_t sha[32];
    int comp_len;

    if ((image_len == 0U) || (image_len > RECOVERY_MAX_IMAGE_SIZE)) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    if (package_size > OTA_PACKAGE_MAX_SIZE) {
        return OTA_FAIL_PACKAGE_SIZE;
    }

    backup_offset = OTA_PACKAGE_OFFSET + align_up_u32(package_size, OTA_FLASH_SECTOR_SIZE);
    if ((backup_offset < OTA_PACKAGE_OFFSET) ||
        (backup_offset > (OTA_PACKAGE_OFFSET + OTA_PACKAGE_MAX_SIZE))) {
        return OTA_FAIL_BACKUP_SIZE;
    }
    backup_cap = (OTA_PACKAGE_OFFSET + OTA_PACKAGE_MAX_SIZE) - backup_offset;
    if (backup_cap <= sizeof(meta)) {
        return OTA_FAIL_BACKUP_SIZE;
    }
    data_cap = backup_cap - sizeof(meta);

    if (part_id == OTA_PART_PS) {
        comp_len = recovery_lz4_compress_default(image, image_len,
                                                 s_backup_buf + sizeof(meta),
                                                 data_cap);
        if (comp_len <= 0) {
            return OTA_FAIL_BACKUP_COMPRESS;
        }
        flags = OTA_BACKUP_FLAG_LZ4;
        stored_len = (uint32_t)comp_len;
    } else {
        if (image_len > data_cap) {
            return OTA_FAIL_BACKUP_SIZE;
        }
        memcpy(s_backup_buf + sizeof(meta), image, image_len);
    }

    if (stored_len > data_cap) {
        return OTA_FAIL_BACKUP_SIZE;
    }

    backup_meta_fill(&meta, part_id, flags, image_len, stored_len, image_sha);
    memcpy(s_backup_buf, &meta, sizeof(meta));
    total_len = sizeof(meta) + stored_len;

    if (recovery_flash_erase(backup_offset, total_len) != 0) {
        return OTA_FAIL_FLASH_ERASE;
    }
    if (recovery_flash_write(backup_offset, s_backup_buf, total_len) != 0) {
        return OTA_FAIL_FLASH_WRITE;
    }
    if (recovery_flash_read(backup_offset, &check, sizeof(check)) != 0) {
        return OTA_FAIL_BACKUP_READ;
    }
    if ((check.magic != OTA_BACKUP_META_MAGIC) ||
        (check.version != OTA_BACKUP_META_VERSION) ||
        (check.part_id != part_id) ||
        (check.image_size != image_len) ||
        (check.stored_size != stored_len) ||
        (check.flags != flags) ||
        (memcmp(check.image_sha, image_sha, sizeof(check.image_sha)) != 0) ||
        (!backup_meta_crc_ok(&check))) {
        return OTA_FAIL_BACKUP_META_VERIFY;
    }
    if (recovery_flash_read(backup_offset + sizeof(meta), s_backup_buf, stored_len) != 0) {
        return OTA_FAIL_BACKUP_READ;
    }

    if ((flags & OTA_BACKUP_FLAG_LZ4) != 0U) {
        comp_len = recovery_lz4_decompress_safe(s_backup_buf, stored_len,
                                                s_image_buf, RECOVERY_MAX_IMAGE_SIZE);
        if ((comp_len < 0) || ((uint32_t)comp_len != image_len)) {
            return OTA_FAIL_BACKUP_DECOMPRESS;
        }
        (void)sha256_buffer(s_image_buf, image_len, sha);
    } else {
        (void)sha256_buffer(s_backup_buf, stored_len, sha);
    }

    return recovery_sha256_equal(sha, image_sha) ? OTA_FAIL_NONE : OTA_FAIL_BACKUP_IMAGE_SHA;
}

static int load_backup_image(const recovery_partition_t *part,
                             uint32_t package_size,
                             const uint8_t image_sha[32],
                             uint32_t *image_len)
{
    ota_backup_meta_t meta;
    uint32_t backup_offset;
    uint32_t backup_cap;
    uint8_t sha[32];
    int len;

    if (package_size > OTA_PACKAGE_MAX_SIZE) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    backup_offset = OTA_PACKAGE_OFFSET + align_up_u32(package_size, OTA_FLASH_SECTOR_SIZE);
    backup_cap = OTA_PACKAGE_OFFSET + OTA_PACKAGE_MAX_SIZE - backup_offset;
    if (backup_cap <= sizeof(meta)) {
        return OTA_FAIL_BACKUP_SIZE;
    }
    if (recovery_flash_read(backup_offset, &meta, sizeof(meta)) != 0) {
        return OTA_FAIL_BACKUP_READ;
    }
    if ((meta.magic != OTA_BACKUP_META_MAGIC) ||
        (meta.version != OTA_BACKUP_META_VERSION) ||
        (!backup_meta_crc_ok(&meta)) ||
        (meta.part_id != part->id) ||
        (meta.image_size == 0U) || (meta.image_size > part->size) ||
        (meta.image_size > sizeof(s_image_buf)) ||
        (meta.stored_size == 0U) ||
        (meta.stored_size > (backup_cap - sizeof(meta))) ||
        (meta.stored_size > sizeof(s_backup_buf)) ||
        (meta.flags != ((part->id == OTA_PART_PS) ? OTA_BACKUP_FLAG_LZ4 : 0U)) ||
        ((meta.flags == 0U) && (meta.stored_size != meta.image_size)) ||
        (!recovery_sha256_equal(meta.image_sha, image_sha))) {
        return OTA_FAIL_BACKUP_META_VERIFY;
    }
    if (recovery_flash_read(backup_offset + sizeof(meta), s_backup_buf,
                            meta.stored_size) != 0) {
        return OTA_FAIL_BACKUP_READ;
    }
    if (meta.flags == OTA_BACKUP_FLAG_LZ4) {
        len = recovery_lz4_decompress_safe(s_backup_buf, meta.stored_size,
                                          s_image_buf, meta.image_size);
        if ((len < 0) || ((uint32_t)len != meta.image_size)) {
            return OTA_FAIL_BACKUP_DECOMPRESS;
        }
    } else {
        memcpy(s_image_buf, s_backup_buf, meta.image_size);
    }
    (void)sha256_buffer(s_image_buf, meta.image_size, sha);
    if (!recovery_sha256_equal(sha, image_sha)) {
        return OTA_FAIL_BACKUP_IMAGE_SHA;
    }
    *image_len = meta.image_size;
    return OTA_FAIL_NONE;
}

static int update_partition(ota_boot_flag_t *flag,
                            uint32_t part_id,
                            const ota_partition_info_t *info,
                            uint32_t package_size)
{
    const recovery_partition_t *part = recovery_partition_find(part_id);
    old_reader_ctx_t read_ctx;
    uint8_t sha[32];
    uint32_t new_len = 0U;
    int rc;

    if ((info->offset == 0U) && (info->size == 0U)) {
        return OTA_FAIL_NONE;
    }
    if (part == 0) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    if ((info->old_image_size == 0U) || (info->old_image_size > part->size) ||
        (info->old_image_size > RECOVERY_MAX_IMAGE_SIZE)) {
        return OTA_FAIL_PACKAGE_SIZE;
    }

    if ((flag->curr_partition == part_id) &&
        (flag->curr_image_state == OTA_IMAGE_UPGRADING_SAVE)) {
        /* The old image may already be erased. Use only the saved new image. */
        rc = load_backup_image(part, package_size, info->new_image_sha, &new_len);
        if (rc != OTA_FAIL_NONE) {
            return rc;
        }
        io_printf("recovery: part %lu(%s) resume saved image\r\n",
                  (unsigned long)part_id, part->name);
        goto write_image;
    }

    flag->curr_partition = part_id;
    flag->curr_image_state = OTA_IMAGE_UPGRADING_START;
    if (recovery_flag_write(flag) != 0) {
        return RECOVERY_FLAG_WRITE_FAILED;
    }
    recovery_log_image_state(part_id, part, flag->curr_image_state);

    io_printf("recovery: part %lu(%s) start offset=0x%08lx size=%lu old=%lu\r\n",
              (unsigned long)part_id, part->name,
              (unsigned long)info->offset,
              (unsigned long)info->size,
              (unsigned long)info->old_image_size);

    if (read_diff_payload(info, package_size) != 0) {
        return OTA_FAIL_PACKAGE_SIZE;
    }
    (void)sha256_buffer(s_diff_buf, info->size, sha);
    if (!recovery_sha256_equal(sha, info->ota_sha)) {
        return OTA_FAIL_DIFF_CHECK;
    }
    io_printf("recovery: part %lu(%s) diff check ok\r\n",
              (unsigned long)part_id, part->name);

    read_ctx.part = part;
    if (recovery_patch_apply(s_diff_buf, info->size,
                             s_image_buf, sizeof(s_image_buf), &new_len,
                             info->old_image_size,
                             old_image_read, &read_ctx) != 0) {
        return OTA_FAIL_PATCH;
    }
    (void)sha256_buffer(s_image_buf, new_len, sha);
    if (!recovery_sha256_equal(sha, info->new_image_sha)) {
        return OTA_FAIL_NEW_IMAGE_SHA;
    }
    io_printf("recovery: part %lu(%s) image check ok new=%lu\r\n",
              (unsigned long)part_id, part->name, (unsigned long)new_len);

    rc = save_backup_image(part_id, s_image_buf, new_len,
                           package_size, info->new_image_sha);
    if (rc != OTA_FAIL_NONE) {
        return rc;
    }
    io_printf("recovery: part %lu(%s) backup check ok\r\n",
              (unsigned long)part_id, part->name);

    flag->curr_image_state = OTA_IMAGE_UPGRADING_SAVE;
    if (recovery_flag_write(flag) != 0) {
        return RECOVERY_FLAG_WRITE_FAILED;
    }
    recovery_log_image_state(part_id, part, flag->curr_image_state);

write_image:
    rc = write_target_partition(part, s_image_buf, new_len);
    if (rc != OTA_FAIL_NONE) {
        return rc;
    }

    if (recovery_flash_sha256(part->offset, new_len, sha) != 0 ||
        !recovery_sha256_equal(sha, info->new_image_sha)) {
        return OTA_FAIL_FLASH_VERIFY;
    }
    io_printf("recovery: part %lu(%s) flash check ok\r\n",
              (unsigned long)part_id, part->name);

    flag->curr_image_state = OTA_IMAGE_DONE;
    if (recovery_flag_write(flag) != 0) {
        return RECOVERY_FLAG_WRITE_FAILED;
    }
    recovery_log_image_state(part_id, part, flag->curr_image_state);
    io_printf("recovery: part %lu(%s) done\r\n",
              (unsigned long)part_id, part->name);
    return OTA_FAIL_NONE;
}

static int erase_nv_data_and_finish(ota_boot_flag_t *flag)
{
    io_printf("recovery: erase NVRW and NVRW-bak\r\n");
    if (recovery_nv_data_erase() != 0) {
        io_printf("recovery: erase NV data failed, retry recovery\r\n");
        reset_mode_set(RESET_TO_NORMAL);
        return -1;
    }

    if (recovery_flag_set_pending_success(flag) != 0) {
        io_printf("recovery: pending success update failed, retry recovery\r\n");
        reset_mode_set(RESET_TO_NORMAL);
        return -1;
    }

    io_printf("recovery: success, reboot normal\r\n");
    reset_mode_set(RESET_TO_NORMAL);
    return 0;
}

int recovery_main(void)
{
    ota_boot_flag_t flag;
    ota_header_t header;
    int fail;
    uint32_t i;

    io_printf("recovery: start\r\n");
    if (recovery_flash_init() != 0) {
        io_printf("recovery: nor init failed\r\n");
        return -1;
    }
    if (recovery_flag_read(&flag) != 0) {
        io_printf("recovery: flag invalid, reboot normal\r\n");
        reset_mode_set(RESET_TO_NORMAL);
        return -1;
    }
    if (flag.mode != OTA_MODE_OTA) {
        io_printf("recovery: mode normal\r\n");
        reset_mode_set(RESET_TO_NORMAL);
        return 0;
    }
    if ((flag.curr_partition == OTA_PART_NV) &&
        (flag.curr_image_state == OTA_IMAGE_NV_DATA_ERASING)) {
        io_printf("recovery: resume NV data erase\r\n");
        return erase_nv_data_and_finish(&flag);
    }
    if (recovery_flag_inc_retry_count(&flag) != 0) {
        io_printf("recovery: retry count update failed\r\n");
        reset_mode_set(RESET_TO_NORMAL);
        return -1;
    }
    if (flag.recovery_retry_count >= OTA_MAX_RETRY_COUNT) {
        io_printf("recovery: retry exceeded %lu\r\n",
                  (unsigned long)flag.recovery_retry_count);
        (void)recovery_flag_set_failed(&flag, OTA_FAIL_RECOVERY_RETRY_EXCEEDED);
        reset_mode_set(RESET_TO_NORMAL);
        return -1;
    }

    fail = package_read_header(&header);
    if (fail != OTA_FAIL_NONE) {
        io_printf("recovery: package check failed %d(%s)\r\n",
                  fail, fail_cause_name(fail));
        (void)recovery_flag_set_failed(&flag, (uint32_t)fail);
        reset_mode_set(RESET_TO_NORMAL);
        return -1;
    }
    io_printf("recovery: package check ok sign=%lu size=%lu\r\n",
              (unsigned long)header.sign_enable,
              (unsigned long)header.package_size);

    io_printf("recovery: ota target %lu.%lu.%lu size=%lu\r\n",
              (unsigned long)header.version_major,
              (unsigned long)header.version_minor,
              (unsigned long)header.version_patch,
              (unsigned long)header.package_size);

    i = 0U;
    if ((flag.curr_partition != OTA_PART_NONE) ||
        (flag.curr_image_state != OTA_IMAGE_UNKNOWN)) {
        if ((flag.curr_partition >= OTA_PARTITION_COUNT) ||
            (recovery_partition_find(flag.curr_partition) == 0) ||
            (header.partitions[flag.curr_partition].size == 0U) ||
            ((flag.curr_image_state != OTA_IMAGE_UPGRADING_START) &&
             (flag.curr_image_state != OTA_IMAGE_UPGRADING_SAVE) &&
             (flag.curr_image_state != OTA_IMAGE_DONE))) {
            io_printf("recovery: invalid partition resume state\r\n");
            (void)recovery_flag_set_failed(&flag, OTA_FAIL_UNKNOWN);
            reset_mode_set(RESET_TO_NORMAL);
            return -1;
        }
        i = flag.curr_partition;
        if (flag.curr_image_state == OTA_IMAGE_DONE) {
            i++;
        }
        recovery_log_image_state(flag.curr_partition,
                                 recovery_partition_find(flag.curr_partition),
                                 flag.curr_image_state);
    }

    for (; i < OTA_PARTITION_COUNT; i++) {
        fail = update_partition(&flag, i, &header.partitions[i],
                                header.package_size);
        if (fail != OTA_FAIL_NONE) {
            if (fail == RECOVERY_FLAG_WRITE_FAILED) {
                /* Keep the persisted state and both copies' recovery path intact. */
                io_printf("recovery: partition state update failed, retry recovery\r\n");
                reset_mode_set(RESET_TO_NORMAL);
                return -1;
            }
            io_printf("recovery: part %lu failed %d(%s)\r\n",
                      (unsigned long)i, fail, fail_cause_name(fail));
            (void)recovery_flag_set_failed(&flag, (uint32_t)fail);
            reset_mode_set(RESET_TO_NORMAL);
            return -1;
        }
    }

    if ((header.partitions[OTA_PART_NV].offset != 0U) ||
        (header.partitions[OTA_PART_NV].size != 0U)) {
        flag.curr_partition = OTA_PART_NV;
        flag.curr_image_state = OTA_IMAGE_NV_DATA_ERASING;
        flag.recovery_retry_count = 0U;
        if (recovery_flag_write(&flag) != 0) {
            io_printf("recovery: NV data erase state update failed\r\n");
            return -1;
        }
        recovery_log_image_state(OTA_PART_NV,
                                 recovery_partition_find(OTA_PART_NV),
                                 flag.curr_image_state);
        return erase_nv_data_and_finish(&flag);
    }

    if (recovery_flag_set_pending_success(&flag) != 0) {
        io_printf("recovery: pending success update failed\r\n");
        return -1;
    }
    io_printf("recovery: success, reboot normal\r\n");
    reset_mode_set(RESET_TO_NORMAL);
    return 0;
}

static void recovery_task(void *arg)
{
    (void)arg;
    (void)recovery_main();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

int main(void)
{
    extern void rtos_printf_init(void);

    recovery_invalidate_ap_vtickwatch();
    bsp_uart_init();
    rtos_printf_init();
    bsp_gic_init();

    (void)xTaskCreate(recovery_task, "recovery", RECOVERY_TASK_STACK, 0, 2, 0);
    vTaskStartScheduler();

    for (;;) {
    }
}
