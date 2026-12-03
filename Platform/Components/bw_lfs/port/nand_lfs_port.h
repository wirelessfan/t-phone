/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : nand_lfs_port.h
Description : LittleFS mount and partition access interfaces.
History:
***************************************************************************/

#ifndef NAND_LFS_PORT_H
#define NAND_LFS_PORT_H

#include "lfs.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Partition index */
#define LFS_PART_DATA       1

/* Global lfs instances */
extern lfs_t g_lfs_data;

/* true once a partition is successfully mounted */
extern bool g_lfs_data_mounted;

int nand_lfs_mount(void);
void *nand_lfs_malloc(size_t size);
void nand_lfs_free(void *ptr);
size_t nand_lfs_partition_total_bytes(const lfs_t *fs);
size_t nand_lfs_partition_block_size(const lfs_t *fs);

#if defined(U560_LFS_STORAGE_NOR) && (U560_LFS_STORAGE_NOR == 1)
int32_t nor_lfs_quad_dma_read(uint32_t addr, void *buffer, uint32_t size);
int32_t nor_lfs_quad_dma_write(uint32_t addr, const void *buffer, uint32_t size);
int nor_lfs_flash_lock(void);
void nor_lfs_flash_unlock(void);
/* Call after CP enters flight mode. NV erase holds the shared NOR lock. */
int cp_rwnv_data_erase(void);
#endif

#endif /* NAND_LFS_PORT_H */
