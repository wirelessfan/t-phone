/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : spi_flash_w25qxx.h
Description : W25Qxx SPI NOR flash operations.
History:
***************************************************************************/

#ifndef _SPI_NOR_FLASH_H_
#define _SPI_NOR_FLASH_H_

#include "spi.h"
#include "basic_types.h"

#define FLASH_CS_LINE              (0)
#define FLASH_PAGE_SIZE            (0x100)
#define FLASH_SECTOR_SIZE          (0x1000)

#define FLASH_FREQ_DIV_CR8_DEFAULT        (28) // (28) 20
#define FLASH_FREQ_DIV_CR8_32DFS          (2)
#define FLASH_FREQ_DIV_CR8_DMA            (4) // (6)  4
#define FLASH_FREQ_DIV_CR8_FLASH_READ     (4) // (4)  2

/** norflash object type */
typedef struct norflash_t {
    uint8_t spi_master;
    uint8_t cs;
    uint32_t spi_freq;

    uint32_t page_sz;
    uint32_t sector_sz;
    uint8_t write_buf[4 + FLASH_PAGE_SIZE];
    uint32_t write_buf_32[(1 + FLASH_PAGE_SIZE) >> 2];
} NORFLASH_DEF, *NORFLASH_DEF_PTR;

#define NORFLASH_DEF(name, spi_master_id, cs_line, page, sector) \
    NORFLASH_DEF __ ## name = {                   \
        .spi_master = spi_master_id,               \
        .cs = cs_line,                       \
        .page_sz = page,                   \
        .sector_sz = sector                   \
    };                               \
    NORFLASH_DEF_PTR name = &__ ## name               \

#ifdef __cplusplus
extern "C" {
#endif

extern int32_t norflash_read_status(NORFLASH_DEF_PTR dev);
extern uint32_t norflash_read_id(NORFLASH_DEF_PTR dev);
extern uint32_t norflash_quad_read_id(NORFLASH_DEF_PTR dev);
extern int32_t norflash_read(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, void *data);
extern int32_t norflash_write_enable(NORFLASH_DEF_PTR dev);
extern int32_t norflash_erase(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size);
extern int32_t norflash_erase_block_64(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size);
extern int32_t norflash_write(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, const void *data);
extern int32_t norflash_wait_ready(NORFLASH_DEF_PTR dev);
extern int32_t norflash_dev_init(NORFLASH_DEF_PTR dev, struct spi_desc *desc, const struct spi_init_param *param);
extern int32_t norflash_reset(NORFLASH_DEF_PTR dev);
extern uint32_t norflash_get_capacity_by_sfdp(NORFLASH_DEF_PTR dev);
extern int32_t norflash_quad_dma_read(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, void *data);
extern int32_t norflash_quad_dma_write(NORFLASH_DEF_PTR dev, uint32_t address, uint32_t size, const void *data);
extern int32_t norflash_init();

#ifdef __cplusplus
}
#endif

#endif /* _SPI_NOR_FLASH_H_ */
