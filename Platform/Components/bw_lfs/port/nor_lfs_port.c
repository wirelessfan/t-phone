/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : nor_lfs_port.c
Description : LittleFS block device operations for NOR flash.
History:
***************************************************************************/

#include "nand_lfs_port.h"
#include "spi_nor_flash.h"
#include "dw_spi_xfer.h"
#include "basic_state.h"
#include "basic_io.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include <string.h>
#include <stdio.h>
#include <stdbool.h>

/*
 * NOR geometry:
 *   program page = 256 B
 *   erase sector = 4 KB
 *
 * Current NORFLASH driver uses 24-bit addressing, so the whole filesystem
 * layout must stay below 16 MB until 4-byte address support is added.
 *
 * T4 MOD NOR layout:
 *   reserved: 0x00980000 ~ 0x00AFFFFF  (1.5 MB)
 *   ota:      0x00B00000 ~ 0x00F7FFFF  (4.5 MB)
 *   data:     0x00F80000 ~ 0x00FFFFFF  (512 KB, RW)
 */

#define NOR_PAGE_BYTES          FLASH_PAGE_SIZE
#define NOR_BLOCK_BYTES         FLASH_SECTOR_SIZE


#define DATA_OFFSET_BYTES       0x00F80000U
#define DATA_BLOCK_COUNT        (128U)

#define CP_RWNV_OFFSET_BYTES    0x000B0000U
#define CP_RWNV_BACKUP_OFFSET   0x000D0000U
#define CP_RWNV_SIZE_BYTES      0x00020000U

#define LFS_CACHE_SIZE          NOR_PAGE_BYTES
#define LFS_LOOKAHEAD_BYTES     (128U)
#define LFS_BLOCK_CYCLES        (1000)
#define LFS_FILE_CACHE_SLOTS    (8U)

typedef struct {
    const char *name;
    uint32_t offset_bytes;
    uint32_t block_count;
} nor_lfs_partition_t;

/* Global lfs instances */
lfs_t g_lfs_data;

/* Mount state: true once a partition is successfully mounted */
bool g_lfs_data_mounted   = false;

/* Serialise concurrent access from multiple tasks */
static SemaphoreHandle_t s_nor_mutex;
static SemaphoreHandle_t s_lfs_data_lock;

/* Static work buffers - allocated once in BSS */
static uint8_t s_nor_dma_buf[NOR_BLOCK_BYTES]
    __attribute__((aligned(64), section(".dma_uncached")));

static uint8_t s_data_read_buf[LFS_CACHE_SIZE]
    __attribute__((aligned(64), section(".dma_uncached")));
static uint8_t s_data_prog_buf[LFS_CACHE_SIZE]
    __attribute__((aligned(64), section(".dma_uncached")));
static uint8_t s_data_lookahead_buf[LFS_LOOKAHEAD_BYTES] __attribute__((aligned(4)));
static uint8_t s_probe_buf[NOR_PAGE_BYTES]
    __attribute__((aligned(64), section(".dma_uncached")));

static uint8_t s_file_cache_pool[LFS_FILE_CACHE_SLOTS][LFS_CACHE_SIZE]
    __attribute__((aligned(64), section(".dma_uncached")));
static uint32_t s_file_cache_in_use;

extern NORFLASH_DEF_PTR norflash_default;
extern int32_t norflash_init(void);
extern uint8_t __dma_uncached_start__[];
extern uint8_t __dma_uncached_end__[];


static const nor_lfs_partition_t s_data_part = {
    .name = "data",
    .offset_bytes = DATA_OFFSET_BYTES,
    .block_count = DATA_BLOCK_COUNT,
};

void *nand_lfs_malloc(size_t size)
{
    void *ptr = NULL;

    if (size != LFS_CACHE_SIZE) {
        return pvPortMalloc(size);
    }

    taskENTER_CRITICAL();
    for (uint32_t slot = 0; slot < LFS_FILE_CACHE_SLOTS; slot++) {
        uint32_t mask = (1UL << slot);
        if ((s_file_cache_in_use & mask) == 0U) {
            s_file_cache_in_use |= mask;
            ptr = s_file_cache_pool[slot];
            break;
        }
    }
    taskEXIT_CRITICAL();

    return ptr;
}

void nand_lfs_free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }

    taskENTER_CRITICAL();
    for (uint32_t slot = 0; slot < LFS_FILE_CACHE_SLOTS; slot++) {
        if (ptr == s_file_cache_pool[slot]) {
            s_file_cache_in_use &= ~(1UL << slot);
            taskEXIT_CRITICAL();
            return;
        }
    }
    taskEXIT_CRITICAL();

    vPortFree(ptr);
}

static uint32_t nor_lfs_addr(const nor_lfs_partition_t *part, lfs_block_t block, lfs_off_t off)
{
    return part->offset_bytes + ((uint32_t)block * NOR_BLOCK_BYTES) + (uint32_t)off;
}

static bool nor_lfs_buffer_is_uncached(const void *buffer, lfs_size_t size)
{
    uintptr_t start = (uintptr_t)buffer;
    uintptr_t end = start + (uintptr_t)size;

    return (start >= (uintptr_t)__dma_uncached_start__) &&
           (end <= (uintptr_t)__dma_uncached_end__);
}

int32_t nor_lfs_quad_dma_read(uint32_t addr, void *buffer, uint32_t size)
{
    uint32_t done = 0U;
    int32_t ret;

    if (buffer == NULL) {
        return -1;
    }

    if (size == 0U) {
        return 0;
    }

    if (s_nor_mutex == NULL) {
        return -1;
    }

    xSemaphoreTake(s_nor_mutex, portMAX_DELAY);

    if (nor_lfs_buffer_is_uncached(buffer, (lfs_size_t)size) &&
        ((addr & 0x3U) == 0U) &&
        ((((uintptr_t)buffer) & 0x3U) == 0U) &&
        ((size & 0x3U) == 0U)) {
        ret = norflash_quad_dma_read(norflash_default, addr, size, buffer);
        xSemaphoreGive(s_nor_mutex);
        return (ret == (int32_t)size) ? ret : -1;
    }

    while (done < size) {
        uint32_t cur_addr = addr + done;
        uint32_t dma_addr = cur_addr & ~0x3U;
        uint32_t head = cur_addr - dma_addr;
        uint32_t read_len = size - done;
        uint32_t dma_len;

        if (read_len > ((uint32_t)sizeof(s_nor_dma_buf) - head)) {
            read_len = (uint32_t)sizeof(s_nor_dma_buf) - head;
        }
        dma_len = (head + read_len + 3U) & ~0x3U;

        ret = norflash_quad_dma_read(norflash_default,
                                   dma_addr,
                                   dma_len,
                                   s_nor_dma_buf);
        if (ret != (int32_t)dma_len) {
            xSemaphoreGive(s_nor_mutex);
            return -1;
        }

        memcpy((uint8_t *)buffer + done, s_nor_dma_buf + head, (size_t)read_len);
        done += read_len;
    }

    xSemaphoreGive(s_nor_mutex);

    return (int32_t)size;
}

int32_t nor_lfs_quad_dma_write(uint32_t addr, const void *buffer, uint32_t size)
{
    const uint8_t *src = (const uint8_t *)buffer;
    uint32_t done = 0U;
    int32_t ret;

    if (buffer == NULL) {
        return -1;
    }

    if (size == 0U) {
        return 0;
    }

    if (s_nor_mutex == NULL) {
        return -1;
    }

    xSemaphoreTake(s_nor_mutex, portMAX_DELAY);

    if (nor_lfs_buffer_is_uncached(buffer, (lfs_size_t)size) &&
        ((addr & 0x3U) == 0U) &&
        ((((uintptr_t)buffer) & 0x3U) == 0U) &&
        ((size & 0x3U) == 0U)) {
        ret = norflash_quad_dma_write(norflash_default, addr, size, buffer);
        xSemaphoreGive(s_nor_mutex);
        return (ret == (int32_t)size) ? ret : -1;
    }

    while (done < size) {
        uint32_t cur_addr = addr + done;
        uint32_t dma_addr = cur_addr & ~0x3U;
        uint32_t head = cur_addr - dma_addr;
        uint32_t write_len = size - done;
        uint32_t dma_len;

        if (write_len > ((uint32_t)sizeof(s_nor_dma_buf) - head)) {
            write_len = (uint32_t)sizeof(s_nor_dma_buf) - head;
        }
        dma_len = (head + write_len + 3U) & ~0x3U;

        ret = norflash_quad_dma_read(norflash_default,
                                   dma_addr,
                                   dma_len,
                                   s_nor_dma_buf);
        if (ret != (int32_t)dma_len) {
            xSemaphoreGive(s_nor_mutex);
            return -1;
        }

        memcpy(s_nor_dma_buf + head, src + done, (size_t)write_len);

        ret = norflash_quad_dma_write(norflash_default,
                                    dma_addr,
                                    dma_len,
                                    s_nor_dma_buf);
        if (ret != (int32_t)dma_len) {
            xSemaphoreGive(s_nor_mutex);
            return -1;
        }

        done += write_len;
    }

    xSemaphoreGive(s_nor_mutex);

    return (int32_t)size;
}

int nor_lfs_flash_lock(void)
{
    if ((s_nor_mutex == NULL) ||
        (xSemaphoreTake(s_nor_mutex, portMAX_DELAY) != pdTRUE)) {
        return -1;
    }

    return 0;
}

int cp_rwnv_data_erase(void)
{
    int ret = 0;

    /* Share the NOR lock with CP NV requests and AP flash operations. */
    if (nor_lfs_flash_lock() != 0)
    {
        return -1;
    }

    if (norflash_erase(norflash_default, CP_RWNV_OFFSET_BYTES,
                    CP_RWNV_SIZE_BYTES) <= 0)
    {
        ret = -1;
    }
    if (norflash_erase(norflash_default, CP_RWNV_BACKUP_OFFSET,
                    CP_RWNV_SIZE_BYTES) <= 0)
    {
        ret = -1;
    }

    nor_lfs_flash_unlock();
    return ret;
}

void nor_lfs_flash_unlock(void)
{
    xSemaphoreGive(s_nor_mutex);
}

static bool nor_partition_is_erased(const nor_lfs_partition_t *part)
{
    uint32_t size = part->block_count * NOR_BLOCK_BYTES;
    for (uint32_t offset = 0; offset < size; offset += sizeof(s_probe_buf)) {
        if (nor_lfs_quad_dma_read(part->offset_bytes + offset, s_probe_buf,
                                  sizeof(s_probe_buf)) != (int32_t)sizeof(s_probe_buf)) {
            return false;
        }
        for (size_t i = 0; i < sizeof(s_probe_buf); i++) {
            if (s_probe_buf[i] != 0xFFU) {
                return false;
            }
        }
    }
    return true;
}

static int nor_lfs_read(const struct lfs_config *c, lfs_block_t block,
                        lfs_off_t off, void *buffer, lfs_size_t size)
{
    const nor_lfs_partition_t *part = (const nor_lfs_partition_t *)c->context;
    uint32_t addr;
    int32_t ret;

    if (((uint32_t)off + (uint32_t)size) > NOR_BLOCK_BYTES) {
        return LFS_ERR_INVAL;
    }

    addr = nor_lfs_addr(part, block, off);

    ret = nor_lfs_quad_dma_read(addr, buffer, size);

    if (ret != (int32_t)size) {
        io_printf("nor_lfs: read fail part=%s lfs_blk=%lu off=%lu size=%lu addr=0x%08lx ret=%ld\r\n",
                  part->name, (unsigned long)block, (unsigned long)off,
                  (unsigned long)size, (unsigned long)addr, (long)ret);
        return LFS_ERR_IO;
    }

    return LFS_ERR_OK;
}


static int nor_lfs_prog(const struct lfs_config *c, lfs_block_t block,
                        lfs_off_t off, const void *buffer, lfs_size_t size)
{
    const nor_lfs_partition_t *part = (const nor_lfs_partition_t *)c->context;
    uint32_t addr;
    int32_t ret;

    if (((uint32_t)off + (uint32_t)size) > NOR_BLOCK_BYTES) {
        return LFS_ERR_INVAL;
    }

    addr = nor_lfs_addr(part, block, off);

    ret = nor_lfs_quad_dma_write(addr, buffer, (uint32_t)size);

    if (ret != (int32_t)size) {
        io_printf("nor_lfs: prog fail part=%s lfs_blk=%lu off=%lu size=%lu addr=0x%08lx ret=%ld\r\n",
                  part->name, (unsigned long)block, (unsigned long)off,
                  (unsigned long)size, (unsigned long)addr, (long)ret);
        return LFS_ERR_IO;
    }

    return LFS_ERR_OK;
}


static int nor_lfs_erase(const struct lfs_config *c, lfs_block_t block)
{
    const nor_lfs_partition_t *part = (const nor_lfs_partition_t *)c->context;
    uint32_t addr = nor_lfs_addr(part, block, 0U);
    int32_t ret;

    if (nor_lfs_flash_lock() != 0) {
        return LFS_ERR_IO;
    }
    ret = norflash_erase(norflash_default, addr, NOR_BLOCK_BYTES);
    nor_lfs_flash_unlock();

    if (ret != 1) {
        io_printf("nor_lfs: erase fail part=%s lfs_blk=%lu addr=0x%08lx ret=%ld\r\n",
                  part->name, (unsigned long)block, (unsigned long)addr, (long)ret);
        return LFS_ERR_IO;
    }

    return LFS_ERR_OK;
}


static int nor_lfs_sync(const struct lfs_config *c)
{
    (void)c;
    return LFS_ERR_OK;
}



static int lfs_data_lock_cb(const struct lfs_config *c)
{
    (void)c;
    xSemaphoreTake(s_lfs_data_lock, portMAX_DELAY);
    return 0;
}

static int lfs_data_unlock_cb(const struct lfs_config *c)
{
    (void)c;
    xSemaphoreGive(s_lfs_data_lock);
    return 0;
}


static const struct lfs_config s_data_cfg = {
    .context        = (void *)&s_data_part,
    .read           = nor_lfs_read,
    .prog           = nor_lfs_prog,
    .erase          = nor_lfs_erase,
    .sync           = nor_lfs_sync,
    .lock           = lfs_data_lock_cb,
    .unlock         = lfs_data_unlock_cb,

    .read_size      = LFS_CACHE_SIZE,
    .prog_size      = LFS_CACHE_SIZE,
    .block_size     = NOR_BLOCK_BYTES,
    .block_count    = DATA_BLOCK_COUNT,
    .cache_size     = LFS_CACHE_SIZE,
    .lookahead_size = LFS_LOOKAHEAD_BYTES,
    .block_cycles   = LFS_BLOCK_CYCLES,

    .read_buffer        = s_data_read_buf,
    .prog_buffer        = s_data_prog_buf,
    .lookahead_buffer   = s_data_lookahead_buf,
};

size_t nand_lfs_partition_total_bytes(const lfs_t *fs)
{
    if (fs == &g_lfs_data) {
        return (size_t)DATA_BLOCK_COUNT * (size_t)NOR_BLOCK_BYTES;
    }
    return 0U;
}

size_t nand_lfs_partition_block_size(const lfs_t *fs)
{
    (void)fs;
    return (size_t)NOR_BLOCK_BYTES;
}

int nand_lfs_mount(void)
{
    int err;
    int data_err   = LFS_ERR_OK;
    int init_ret;

    init_ret = norflash_init();
    if (init_ret != E_OK) {
        io_printf("nor_lfs: NOR init failed (%d)\r\n", init_ret);
        return -1;
    }

    s_nor_mutex = xSemaphoreCreateMutex();
    configASSERT(s_nor_mutex);
    s_lfs_data_lock = xSemaphoreCreateMutex();
    configASSERT(s_lfs_data_lock);
    err = lfs_mount(&g_lfs_data, &s_data_cfg);
    if (err == LFS_ERR_CORRUPT && nor_partition_is_erased(&s_data_part)) {
        err = lfs_format(&g_lfs_data, &s_data_cfg);
        if (err == LFS_ERR_OK) {
            err = lfs_mount(&g_lfs_data, &s_data_cfg);
        }
    }

    if (err == LFS_ERR_OK) {
        g_lfs_data_mounted = true;
        io_printf("nor_lfs: data mounted (RW, 0x%08lx~0x%08lx)\r\n",
                  (unsigned long)DATA_OFFSET_BYTES,
                  (unsigned long)(DATA_OFFSET_BYTES + (DATA_BLOCK_COUNT * NOR_BLOCK_BYTES) - 1U));

        {
            lfs_file_t flag;
            if (lfs_file_open(&g_lfs_data, &flag, "/.factory_reset", LFS_O_RDONLY) == LFS_ERR_OK) {
                lfs_file_close(&g_lfs_data, &flag);
                io_printf("nor_lfs: factory-reset flag found; reformatting data partition\r\n");
                lfs_unmount(&g_lfs_data);
                g_lfs_data_mounted = false;
                err = lfs_format(&g_lfs_data, &s_data_cfg);
                if (err == LFS_ERR_OK) {
                    err = lfs_mount(&g_lfs_data, &s_data_cfg);
                }
                if (err == LFS_ERR_OK) {
                    g_lfs_data_mounted = true;
                    io_printf("nor_lfs: data remounted after factory reset (RW)\r\n");
                } else {
                    data_err = err;
                    io_printf("nor_lfs: data remount after factory reset failed (%d)\r\n", err);
                }
            }
        }
    } else {
        data_err = err;
        io_printf("nor_lfs: data mount failed (%d)\r\n", err);
    }

    return data_err;
}
