/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_flash.c
Description : Recovery access to NOR flash.
History:
***************************************************************************/

#include "recovery_flash.h"

#include "recovery_crypto.h"
#include "spi_nor_flash.h"

#include <string.h>

#define NV_DATA_PARTITION_COUNT  2U

typedef struct
{
    uint32_t offset;
    uint32_t size;
} nv_data_partition_t;

extern NORFLASH_DEF_PTR norflash_default;
extern int32_t norflash_init(void);

static const recovery_partition_t s_partitions[OTA_PARTITION_COUNT] = {
    { OTA_PART_CM3, "cm3", 0x000F0000U, 0x00010000U },
    { OTA_PART_NV, "NVOTA", 0x00090000U, 0x00020000U },
    { OTA_PART_PS, "ps.bin", 0x00100000U, 0x00400000U },
    { OTA_PART_PHY, "phy.bin", 0x00500000U, 0x00200000U },
    { OTA_PART_AP_ROOTFS, "reserved", 0U, 0U },
    { OTA_PART_AP_KERNEL, "ap_kernel", 0x00700000U, 0x00280000U },
    { OTA_PART_RESERVED_0, "reserved0", 0U, 0U },
    { OTA_PART_RESERVED_1, "reserved1", 0U, 0U },
};

static const nv_data_partition_t s_nv_data_partitions[NV_DATA_PARTITION_COUNT] = {
    { 0x000B0000U, 0x00020000U },
    { 0x000D0000U, 0x00020000U },
};

static uint8_t s_sector_buf[FLASH_SECTOR_SIZE] __attribute__((aligned(64)));
static uint8_t s_hash_buf[4096U] __attribute__((aligned(64)));
static uint8_t s_flash_dma_buf[FLASH_SECTOR_SIZE]
    __attribute__((aligned(64), section(".dma_uncached")));

extern uint8_t __dma_uncached_start__[];
extern uint8_t __dma_uncached_end__[];

static int recovery_flash_buffer_is_uncached(const void *buf, uint32_t len)
{
    uintptr_t start = (uintptr_t)buf;
    uintptr_t end = start + (uintptr_t)len;

    return (start >= (uintptr_t)__dma_uncached_start__) &&
           (end <= (uintptr_t)__dma_uncached_end__);
}

int recovery_flash_init(void)
{
    return (norflash_init() == 0) ? 0 : -1;
}

int recovery_flash_read(uint32_t addr, void *buf, uint32_t len)
{
    uint32_t done = 0U;
    int32_t ret;

    if ((buf == 0) || (len == 0U) || (addr > NOR_FLASH_SIZE) ||
        (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    if (recovery_flash_buffer_is_uncached(buf, len) &&
        ((addr & 0x3U) == 0U) &&
        ((((uintptr_t)buf) & 0x3U) == 0U) &&
        ((len & 0x3U) == 0U)) {
        ret = norflash_quad_dma_read(norflash_default, addr, len, buf);
        return (ret == (int32_t)len) ? 0 : -1;
    }

    while (done < len) {
        uint32_t cur_addr = addr + done;
        uint32_t dma_addr = cur_addr & ~0x3U;
        uint32_t head = cur_addr - dma_addr;
        uint32_t read_len = len - done;
        uint32_t dma_len;

        if (read_len > ((uint32_t)sizeof(s_flash_dma_buf) - head)) {
            read_len = (uint32_t)sizeof(s_flash_dma_buf) - head;
        }
        dma_len = (head + read_len + 3U) & ~0x3U;

        ret = norflash_quad_dma_read(norflash_default,
                                   dma_addr,
                                   dma_len,
                                   s_flash_dma_buf);
        if (ret != (int32_t)dma_len) {
            return -1;
        }

        memcpy((uint8_t *)buf + done, s_flash_dma_buf + head, (size_t)read_len);
        done += read_len;
    }

    return 0;
}

int recovery_flash_erase(uint32_t addr, uint32_t len)
{
    uint32_t erase_addr;
    uint32_t erase_end;
    int32_t ret;

    if ((len == 0U) || (addr > NOR_FLASH_SIZE) || (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    erase_addr = addr & ~(FLASH_SECTOR_SIZE - 1U);
    erase_end = (addr + len + FLASH_SECTOR_SIZE - 1U) & ~(FLASH_SECTOR_SIZE - 1U);
    ret = norflash_erase(norflash_default, erase_addr, erase_end - erase_addr);
    return (ret > 0) ? 0 : -1;
}

int recovery_flash_write(uint32_t addr, const void *buf, uint32_t len)
{
    const uint8_t *src = (const uint8_t *)buf;
    uint32_t done = 0U;
    int32_t ret;

    if ((buf == 0) || (len == 0U) || (addr > NOR_FLASH_SIZE) ||
        (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    if (recovery_flash_buffer_is_uncached(buf, len) &&
        ((addr & 0x3U) == 0U) &&
        ((((uintptr_t)buf) & 0x3U) == 0U) &&
        ((len & 0x3U) == 0U)) {
        ret = norflash_quad_dma_write(norflash_default, addr, len, buf);
        return (ret == (int32_t)len) ? 0 : -1;
    }

    while (done < len) {
        uint32_t cur_addr = addr + done;
        uint32_t dma_addr = cur_addr & ~0x3U;
        uint32_t head = cur_addr - dma_addr;
        uint32_t write_len = len - done;
        uint32_t dma_len;

        if (write_len > ((uint32_t)sizeof(s_flash_dma_buf) - head)) {
            write_len = (uint32_t)sizeof(s_flash_dma_buf) - head;
        }
        dma_len = (head + write_len + 3U) & ~0x3U;

        ret = norflash_quad_dma_read(norflash_default,
                                   dma_addr,
                                   dma_len,
                                   s_flash_dma_buf);
        if (ret != (int32_t)dma_len) {
            return -1;
        }

        memcpy(s_flash_dma_buf + head, src + done, (size_t)write_len);

        ret = norflash_quad_dma_write(norflash_default,
                                    dma_addr,
                                    dma_len,
                                    s_flash_dma_buf);
        if (ret != (int32_t)dma_len) {
            return -1;
        }

        done += write_len;
    }

    return 0;
}

int recovery_nv_data_erase(void)
{
    uint32_t offset;
    uint32_t i;
    uint32_t n;
    int ret = 0;

    for (i = 0U; i < NV_DATA_PARTITION_COUNT; i++) {
        if ((s_nv_data_partitions[i].size == 0U) ||
            (recovery_flash_erase(s_nv_data_partitions[i].offset,
                                  s_nv_data_partitions[i].size) != 0)) {
            ret = -1;
            continue;
        }

        offset = 0U;
        while (offset < s_nv_data_partitions[i].size) {
            uint32_t len = s_nv_data_partitions[i].size - offset;

            if (len > sizeof(s_hash_buf)) {
                len = sizeof(s_hash_buf);
            }
            if (recovery_flash_read(s_nv_data_partitions[i].offset + offset,
                                    s_hash_buf, len) != 0) {
                ret = -1;
                break;
            }
            for (n = 0U; n < len; n++) {
                if (s_hash_buf[n] != 0xFFU) {
                    ret = -1;
                    break;
                }
            }
            if (n != len) {
                break;
            }
            offset += len;
        }
    }

    return ret;
}

const recovery_partition_t *recovery_partition_find(uint32_t id)
{
    uint32_t i;

    for (i = 0; i < OTA_PARTITION_COUNT; i++) {
        if ((s_partitions[i].id == id) && (s_partitions[i].size != 0U)) {
            return &s_partitions[i];
        }
    }
    return 0;
}

int recovery_flag_read(ota_boot_flag_t *flag)
{
    if (flag == 0) {
        return -1;
    }
    if (recovery_flash_read(OTA_FLAG_OFFSET, flag, sizeof(*flag)) != 0) {
        return -1;
    }
    if (memcmp(flag->magic, OTA_MAGIC, OTA_MAGIC_SIZE) != 0) {
        return -1;
    }
    return 0;
}

int recovery_flag_read_backup(ota_boot_flag_t *flag)
{
    if (flag == 0) {
        return -1;
    }
    if (recovery_flash_read(OTA_FLAG_BACKUP_OFFSET, flag, sizeof(*flag)) != 0) {
        return -1;
    }
    if (memcmp(flag->magic, OTA_MAGIC, OTA_MAGIC_SIZE) != 0) {
        return -1;
    }
    return 0;
}

static int recovery_flag_write_one(uint32_t addr, const ota_boot_flag_t *flag)
{
    ota_boot_flag_t check;

    memset(s_sector_buf, 0xFF, sizeof(s_sector_buf));
    memcpy(s_sector_buf, flag, sizeof(*flag));
    if (recovery_flash_erase(addr, OTA_FLAG_SIZE) != 0) {
        return -1;
    }
    if (recovery_flash_write(addr, s_sector_buf, OTA_FLAG_SIZE) != 0) {
        return -1;
    }
    if (recovery_flash_read(addr, &check, sizeof(check)) != 0) {
        return -1;
    }
    return (memcmp(&check, flag, sizeof(*flag)) == 0) ? 0 : -1;
}

int recovery_flag_write_backup(const ota_boot_flag_t *flag)
{
    if (flag == 0) {
        return -1;
    }
    return recovery_flag_write_one(OTA_FLAG_BACKUP_OFFSET, flag);
}

int recovery_flag_write(const ota_boot_flag_t *flag)
{
    if (flag == 0) {
        return -1;
    }
    if (recovery_flag_write_one(OTA_FLAG_OFFSET, flag) != 0) {
        return -1;
    }
    return recovery_flag_write_backup(flag);
}

int recovery_flag_set_failed(ota_boot_flag_t *flag, uint32_t fail_cause)
{
    if (flag == 0) {
        return -1;
    }
    flag->mode = OTA_MODE_NORMAL;
    flag->ota_state = OTA_STATE_FAILED;
    flag->fail_cause = fail_cause;
    return recovery_flag_write(flag);
}

int recovery_flag_set_pending_success(ota_boot_flag_t *flag)
{
    if (flag == 0) {
        return -1;
    }
    flag->mode = OTA_MODE_NORMAL;
    flag->ota_state = OTA_STATE_PENDING_SUCCESS;
    flag->fail_cause = OTA_FAIL_NONE;
    flag->curr_partition = OTA_PART_NONE;
    flag->curr_image_state = OTA_IMAGE_DONE;
    flag->recovery_retry_count = 0U;
    return recovery_flag_write(flag);
}

int recovery_flag_inc_retry_count(ota_boot_flag_t *flag)
{
    if (flag == 0) {
        return -1;
    }
    if (flag->recovery_retry_count < 0xFFFFFFFFU) {
        flag->recovery_retry_count++;
    }
    return recovery_flag_write(flag);
}

int recovery_flash_sha256(uint32_t addr, uint32_t len, uint8_t out[32])
{
    recovery_sha256_ctx_t ctx;
    uint32_t done = 0U;

    if ((out == 0) || (addr > NOR_FLASH_SIZE) || (len > (NOR_FLASH_SIZE - addr))) {
        return -1;
    }

    recovery_sha256_init(&ctx);
    while (done < len) {
        uint32_t chunk = len - done;
        if (chunk > sizeof(s_hash_buf)) {
            chunk = sizeof(s_hash_buf);
        }
        if (recovery_flash_read(addr + done, s_hash_buf, chunk) != 0) {
            return -1;
        }
        recovery_sha256_update(&ctx, s_hash_buf, chunk);
        done += chunk;
    }
    recovery_sha256_final(&ctx, out);
    return 0;
}
