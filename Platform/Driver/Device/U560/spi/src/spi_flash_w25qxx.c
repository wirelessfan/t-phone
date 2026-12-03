/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : spi_flash_w25qxx.c
Description : W25Qxx SPI NOR flash operations.
History:
***************************************************************************/

/* ------------------------------------------
 * Copyright (c) 2017, Synopsys, Inc. All rights reserved.

 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:

 * 1) Redistributions of source code must retain the above copyright notice, this
 * list of conditions and the following disclaimer.

 * 2) Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation and/or
 * other materials provided with the distribution.

 * 3) Neither the name of the Synopsys, Inc., nor the names of its contributors may
 * be used to endorse or promote products derived from this software without
 * specific prior written permission.

 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
   --------------------------------------------- */
#include "spi_flash_w25qxx.h"

#include "dev_spi.h"
#include "dw_spi_dev.h"
#include "dw_clk.h"
#include "dw_spi_thansfer.h"
#include "basic_io.h"
#include "basic_state.h"
#include "mem_share.h"

#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/**
 * @name W25QXX SPI Flash Commands
 * @{
 */
#define RDID    0x9F            /*!<read chip ID */
#define RDSR    0x05            /*!< read status register */
#define WRSR    0x01            /*!< write status register */
#define WREN    0x06            /*!< write enablewaitDeviceReady */
#define WRDI    0x04            /*!< write disable */
#define READ    0x03            /*!< read data bytes */
#define SE              0x20    /*!< sector erase */
#define BE32            0x52    /*!< 32KB block erase */
#define BE64            0xD8    /*!< 64KB block erase */
#define CE              0xC7    /*!< chip erase, 0xC7 or 0x60 */
#define PP              0x02    /*!< page program */
#define SRP      0xC0            /*!< set read para */
#define QPIRE    0xEB            /*!< quad read data bytes */
#define QPIPP    0x32            /*!< quad page program */
#define QPIEN    0x38            /*!< QSPI enable */
#define QPIDI    0xFF            /*!< QSPI disable */
#define SFDP_CMD 0x5A            /*!< SFDP read command */
/** @} end of name */

#define W25QXX_NOT_VALID        (0xFFFFFFFF)
#define NORFLASH_BLOCK_32KB     (0x8000)
#define NORFLASH_BLOCK_64KB     (0x10000)

static uint32_t g_spi_fifo_len = 0;

static INLINE void delay(uint32_t count)
{
    while(count--)
    {
        asm volatile("");
    }
}

/**
 * @brief    align up
 * @param[in]    num      data need to align
 * @param[in]    align    align bit
 * @retval    num aligned
 */
static INLINE uint32_t align_up(uint32_t num, uint8_t align)
{
    return ((num+align-1)&(~(align-1)));
}

/**
 * @brief    spi flash spi send command to operate spi flash
 * @param[in]    xfer    spi transfer that need to transfer to spi device
 * @retval    0    success
 * @retval    -1    fail
 */
static int32_t spi_send_cmd(W25QXX_DEF_PTR dev, DEV_SPI_TRANSFER *xfer)
{
    DEV_SPI_PTR spi_flash;
    int32_t ercd = 0;

    spi_flash = dw_spi_get_dev(dev->spi_master);
    qspi_pad_cfg(dev->spi_master, FUNC_SPI);

    taskENTER_CRITICAL();

    /* select device */
    spi_flash->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID((uint32_t)dev->cs));
    ercd = spi_flash->spi_control(SPI_CMD_TRANSFER_POLLING, CONV2VOID(xfer));
    /* deselect device */
    spi_flash->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID((uint32_t)dev->cs));

    taskEXIT_CRITICAL();

    return ercd;
}

static int32_t spi_send_cmd_32(W25QXX_DEF_PTR dev, DEV_SPI_TRANSFER *xfer)
{
    DEV_SPI_PTR spi_flash;
    int32_t ercd = 0;

    spi_flash = dw_spi_get_dev(dev->spi_master);
    qspi_pad_cfg(dev->spi_master, FUNC_SPI);

    spi_flash->spi_control(SPI_CMD_SET_DFS, CONV2VOID(32));
    /* select device */

    spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID(FLASH_FREQ_DIV_CR8_32DFS));

    spi_flash->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID((uint32_t)dev->cs));

    ercd = spi_flash->spi_control(SPI_CMD_TRANSFER_POLLING, CONV2VOID(xfer));
    /* deselect device */
    spi_flash->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID((uint32_t)dev->cs));

    spi_flash->spi_control(SPI_CMD_SET_DFS, CONV2VOID(8));
    spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID((uint32_t)dev->spi_freq));

    return ercd;
}

static int32_t spi_send_cmd_quad(W25QXX_DEF_PTR dev, DEV_SPI_PAK_PTR pak_ptr)
{
    DEV_SPI_PTR spi_flash;
    int32_t ercd = 0;
    uint8_t spi_master = dev->spi_master;

    spi_flash = dw_spi_get_dev(spi_master);

    qspi_pad_cfg(spi_master, FUNC_QSPI);

    /* select device */
    spi_flash->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID((uint32_t)dev->cs));
    // spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID(dev->spi_freq));
    // spi_flash->spi_control(SPI_CMD_SET_CLK_MODE, CONV2VOID(SPI_CLK_MODE_0));

    ercd = spi_flash->spi_control(SPI_CMD_QUAD_READ, CONV2VOID(pak_ptr));
    /* deselect device */
    
    spi_flash->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID((uint32_t)dev->cs));

    qspi_pad_cfg(spi_master, FUNC_SPI);

    return ercd;
}

static int32_t spi_send_cmd_dma(W25QXX_DEF_PTR dev, DEV_DMA_CONFIG_PTR dma_ptr)
{
    DEV_SPI_PTR spi_flash;
    int32_t ercd = 0;
    uint8_t spi_master = dev->spi_master;

    spi_flash = dw_spi_get_dev(spi_master);

    qspi_pad_cfg(spi_master, FUNC_QSPI);

    /* select device */
    spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID(FLASH_FREQ_DIV_CR8_DMA));

    taskENTER_CRITICAL();

    spi_flash->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID((uint32_t)dev->cs));
    ercd = spi_flash->spi_control(SPI_CMD_DMA_XFER, CONV2VOID(dma_ptr));
    /* deselect device */
    spi_flash->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID((uint32_t)dev->cs));

    taskEXIT_CRITICAL();

    spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID((uint32_t)dev->spi_freq));

    qspi_pad_cfg(spi_master, FUNC_SPI);

    return ercd;
}

/**
 * @brief    enable qspi mode
 * @retval    0    success
 * @retval    -1    fail
 */
int32_t w25qxx_quad_enable(W25QXX_DEF_PTR dev)
{
    uint8_t local_buf[3];
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] = QPIEN;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer) != 0) {
        return -1;
    }

    return 0;
}

/**
 * @brief    disable qspi mode
 * @retval    0    success
 * @retval    -1    fail
 */
int32_t w25qxx_quad_disable(W25QXX_DEF_PTR dev)
{
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    /** qspi config */
    qspi_config.transfer_mode = TX_ONLY;
    qspi_config.wait_cycles = PARA_DEFAULT;
    qspi_config.inst_len = INST_LEN_DEFAULT;
    qspi_config.addr_len = PARA_DEFAULT;
    qspi_config.transfer_type = INST_AND_ADDR_QSPI;

    /** qspi data paket */
    qspi_pak.cmd = QPIDI;
    qspi_pak.addr32 = 0U;
    qspi_pak.data_len = 0;
    qspi_pak.data_ptr = NULL;
    qspi_pak.config = &qspi_config;

    if (spi_send_cmd_quad(dev, &qspi_pak) != 0){
        return -1;
    }

    return 0;
}

/**
 * @brief    read the status of spi flash
 * @return    current status of spi flash
 */
int32_t w25qxx_read_status(W25QXX_DEF_PTR dev)
{

    uint8_t local_buf[2];
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] = RDSR;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, local_buf, 1, 1);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer) == 0) {
        return (uint32_t)local_buf[0];
    } else {
        return -1;
    }
}

int32_t w25qxx_read_status_all(W25QXX_DEF_PTR dev)
{

    uint8_t local_buf[3];
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] = RDSR;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, local_buf, 1, 2);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer) == 0) {
        return (local_buf[0] << 8) | local_buf[1];
    } else {
        return -1;
    }
}

uint32_t w25qxx_quad_read_status(W25QXX_DEF_PTR dev)
{
    uint32_t status = 0;
    uint8_t local_buf[3];
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    /** qspi config */
    qspi_config.transfer_mode = RX_ONLY;
    qspi_config.wait_cycles = PARA_DEFAULT;
    qspi_config.inst_len = INST_LEN_DEFAULT;
    qspi_config.addr_len = PARA_DEFAULT;
    qspi_config.transfer_type = INST_AND_ADDR_QSPI;

    /** qspi data paket */
    qspi_pak.cmd = RDSR;
    qspi_pak.addr32 = 0U;
    qspi_pak.data_len = 3;
    qspi_pak.data_ptr = local_buf;
    qspi_pak.config = &qspi_config;

    w25qxx_quad_enable(dev);
    if (spi_send_cmd_quad(dev, &qspi_pak) == 0)
    {
        //status = (local_buf[0] << 16) | (local_buf[1] << 8) | local_buf[2];
        status = (uint32_t)local_buf[0];
    }
    else
    {
        status = W25QXX_NOT_VALID;
    }
    w25qxx_quad_disable(dev);

    return status;
}

/**
 * @brief     enable to write flash
 * @retval    0    success
 * @retval    -1    fail
 */
int32_t w25qxx_write_enable(W25QXX_DEF_PTR dev)
{
    uint8_t local_buf[3];
    DEV_SPI_TRANSFER cmd_xfer;

    int32_t status = 0;
    uint32_t count = 0;

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] wait ready before WREN timeout\r\n");
        return -2;
    }

    do {
        local_buf[0] = WREN;

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd(dev, &cmd_xfer) != 0) {
            io_printf("[norflash] send WREN failed\r\n");
            return -1;
        }

        delay(1000);

        status = w25qxx_read_status(dev);
        count += 1;
        if (status < 0 || count > 10000) {
            io_printf("[norflash] WREN failed, status=0x%08lx, retry=%lu\r\n",
                      (uint32_t)status, count);
            return -1;
        }
    } while (status != 0x02);

    return 0;
}

uint32_t w25qxx_quad_write_enable(W25QXX_DEF_PTR dev)
{
    uint32_t status = 0;
    uint32_t count = 0;
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] wait ready before quad WREN timeout\r\n");
        return -2;
    }

    do{
        /** qspi config */
        qspi_config.transfer_mode = TX_ONLY;
        qspi_config.wait_cycles = PARA_DEFAULT;
        qspi_config.inst_len = INST_LEN_DEFAULT;
        qspi_config.addr_len = PARA_DEFAULT;
        qspi_config.transfer_type = INST_AND_ADDR_QSPI;

        /** qspi data paket */
        qspi_pak.cmd = WREN;
        qspi_pak.addr32 = 0U;
        qspi_pak.data_len = 0U;
        qspi_pak.data_ptr = NULL;
        qspi_pak.config = &qspi_config;

        w25qxx_quad_enable(dev);
        if (spi_send_cmd_quad(dev, &qspi_pak) != 0)
        {
            io_printf("[norflash] send quad WREN failed\r\n");
            return -1;
        }
        w25qxx_quad_disable(dev);

        status = w25qxx_quad_read_status(dev);
        count += 1;
        if (status == W25QXX_NOT_VALID || count > 10000) {
            io_printf("[norflash] quad WREN failed, status=0x%08lx, retry=%lu\r\n",
                      (uint32_t)status, count);
            return -1;
        }

        // if ((status & 0xfc) && (status & 0x02)) {
        //     /** qspi config */
        //     qspi_config.transfer_mode = RX_ONLY;
        //     qspi_config.wait_cycles = PARA_DEFAULT;
        //     qspi_config.inst_len = INST_LEN_DEFAULT;
        //     qspi_config.addr_len = PARA_DEFAULT;
        //     qspi_config.transfer_type = INST_AND_ADDR_QSPI;

        //     /** qspi data paket */
        //     qspi_pak.cmd = WRSR;
        //     qspi_pak.addr32 = 0U;
        //     qspi_pak.data_len = 3;
        //     qspi_pak.data_ptr = local_buf;
        //     qspi_pak.config = &qspi_config;

        //     w25qxx_quad_enable(dev);
        //     if (spi_send_cmd_quad(dev, &qspi_pak) != 0)
        //     {
        //         return -1;
        //     }
        //     w25qxx_quad_disable(dev);
        // }
    } while (status != 0x02);

    status = 0;

    return status;
}

int32_t w25qxx_reset(W25QXX_DEF_PTR dev)
{

    uint8_t reset_cmd[2]= {0x66, 0x99};
    DEV_SPI_TRANSFER cmd_xfer;

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] wait ready before reset timeout\r\n");
        return -2;
    }

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, &reset_cmd[0], 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, &reset_cmd[0], 0, 1);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);
    if(spi_send_cmd(dev, &cmd_xfer)!= 0)
    {
        io_printf("[norflash] send reset enable failed\r\n");
        return -1;
    }

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, &reset_cmd[1], 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, &reset_cmd[1], 0, 1);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);
    if(spi_send_cmd(dev, &cmd_xfer)!= 0)
    {
        io_printf("[norflash] send reset command failed\r\n");
        return -1;
    }

    return SUCCESS;
}

/**
 * @brief    init spi flash related interface
 * @retval    0    success
 * @retval    -1    fail
 */
int32_t w25qxx_init(W25QXX_DEF_PTR dev, struct spi_desc *desc, const struct spi_init_param *param)
{
    DEV_SPI_PTR spi_flash;
    int32_t ret = 0;
    int32_t status;

    dev->spi_freq = param->max_speed_hz;

    ret = dw_spi_init(desc, param);
    if(ret != E_OK && ret != E_OPNED)
    {
         return ret;
    }

    spi_flash = dw_spi_get_dev(dev->spi_master);
    if (spi_flash == NULL) {
        return -1;
    }

    DEV_SPI_INFO *spi_info_ptr = &(spi_flash->spi_info);
    DW_SPI_CTRL *spi_ctrl_ptr = (DW_SPI_CTRL_PTR)(spi_info_ptr->spi_ctrl);
    g_spi_fifo_len = spi_ctrl_ptr->rx_fifo_len;

    ret = w25qxx_reset(dev);
    if (ret != E_OK) {
        io_printf("[norflash] reset failed during init, ret=%ld\r\n", ret);
        return ret;
    }

    status = w25qxx_wait_ready(dev);
    if (status < 0) {
        io_printf("[norflash] init failed during wait ready\r\n");
    }
    return (status < 0) ? status : E_OK;
}

/**
 * @brief    init nor flash with default param
 * @retval    0    success
 * @retval    -1    fail
 */
static struct spi_desc default_desc;
static const struct spi_init_param default_param = {
        .device_id = QSPI_FLASH,
        .max_speed_hz = FLASH_FREQ_DIV_CR8_DEFAULT,
        .chip_select = FLASH_CS_LINE,
        .mode = SPI_MODE_0,
        .extra = NULL,
        .platform_ops = NULL,
};
W25QXX_DEF(norflash_default, QSPI_FLASH, FLASH_CS_LINE, FLASH_PAGE_SIZE, FLASH_SECTOR_SIZE);
int32_t norflash_init()
{
    DEV_SPI_PTR spi_flash;
    int32_t ret = 0;
    int32_t status;

    norflash_default->spi_freq = default_param.max_speed_hz;

    ret = dw_spi_init(&default_desc, &default_param);
    if(ret != E_OK && ret != E_OPNED)
    {
         return ret;
    }

    spi_flash = dw_spi_get_dev(norflash_default->spi_master);
    if (spi_flash == NULL) {
        return -1;
    }

    DEV_SPI_INFO *spi_info_ptr = &(spi_flash->spi_info);
    DW_SPI_CTRL *spi_ctrl_ptr = (DW_SPI_CTRL_PTR)(spi_info_ptr->spi_ctrl);
    g_spi_fifo_len = spi_ctrl_ptr->rx_fifo_len;

    ret = w25qxx_reset(norflash_default);
    if (ret != E_OK) {
        io_printf("[norflash] reset failed during default init, ret=%ld\r\n", ret);
        return ret;
    }

    status = w25qxx_wait_ready(norflash_default);
    if (status < 0) {
        io_printf("[norflash] init failed during wait ready\r\n");
    }
    return (status < 0) ? status : E_OK;
}

#if 0
int32_t w25qxx_init_bootrom(W25QXX_DEF_PTR dev, uint32_t id, uint32_t clk_sel, uint32_t freq_div)
{
    int32_t ret = SUCCESS;
    uint32_t clk = 0;

    dev->spi_freq = freq_div;
    dev->spi_master = id;

    if(CLK_IN_200M == clk_sel)
    {
        clk = QSPI_MCLK;
    }
    else if (CLK_IN_26M == clk_sel)
    {
        clk = QSPI_CLK_26M;
    }
    /** Set spi device Platform Para*/
    switch(id){
         case QSPI_FLASH:
            qspi_pad_cfg(QSPI_FLASH, FUNC_SPI);
            qspi_clk_cfg(QSPI_FLASH_CLK_CTRL, QSPI_MCLK_200M, clk, 0);
            // g_spi_fifo_len = DW_SPI_0_FIFO_LEN;
            break;
         case QSPI_SHARE:
            qspi_pad_cfg(QSPI_SHARE, FUNC_SPI);
            qspi_clk_cfg(QSPI_SHARE_CLK_CTRL, QSPI_MCLK_200M, clk, 0);
            // g_spi_fifo_len = DW_SPI_1_FIFO_LEN;
            break;
         default:
         break;
     }

    DEV_SPI_PTR dw_spi_ptr = dw_spi_get_dev(id);
    ret = dw_spi_ptr->spi_open(DEV_MASTER_MODE, freq_div);
    if(ret != E_OK && ret != E_OPNED)
    {
         return ret;
    }

    DEV_SPI_INFO *spi_info_ptr = &(dw_spi_ptr->spi_info);
    DW_SPI_CTRL *spi_ctrl_ptr = (DW_SPI_CTRL_PTR)(spi_info_ptr->spi_ctrl);
    g_spi_fifo_len = spi_ctrl_ptr->rx_fifo_len;

    w25qxx_reset(dev);

    ret = w25qxx_read_status(dev);

    return ret;
}
#endif

/**
 * @brief    read spi flash identification ID
 * @return    the id of the spi flash
 */
uint32_t w25qxx_read_id(W25QXX_DEF_PTR dev)
{
    uint32_t id = 0;
    uint8_t local_buf[4] = {0};
    DEV_SPI_TRANSFER cmd_xfer;

    local_buf[0] = RDID;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, local_buf, 1, 3);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer) == 0) {
        id = (local_buf[0] << 16) | (local_buf[1] << 8) | local_buf[2];
    } else {
        id = W25QXX_NOT_VALID;
    }

    return id;
}

uint32_t w25qxx_quad_read_id(W25QXX_DEF_PTR dev)
{
    uint32_t id = 0;
    uint8_t local_buf[3];
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    /** qspi config */
    qspi_config.transfer_mode = RX_ONLY;
    qspi_config.wait_cycles = PARA_DEFAULT;
    qspi_config.inst_len = INST_LEN_DEFAULT;
    qspi_config.addr_len = PARA_DEFAULT;
    qspi_config.transfer_type = INST_AND_ADDR_QSPI;

    /** qspi data paket */
    qspi_pak.cmd = RDID;
    qspi_pak.addr32 = 0U;
    qspi_pak.data_len = 3;
    qspi_pak.data_ptr = local_buf;
    qspi_pak.config = &qspi_config;

    w25qxx_quad_enable(dev);
    if (spi_send_cmd_quad(dev, &qspi_pak) == 0)
    {
        id = (local_buf[0] << 16) | (local_buf[1] << 8) | local_buf[2];
    }
    else
    {
        id = W25QXX_NOT_VALID;
    }
    w25qxx_quad_disable(dev);

    return id;
}

/**
 * @brief     Read status and wait while busy flag is set
 * @retval    0    success
 * @retval    -1    fail
 */
int32_t w25qxx_wait_ready(W25QXX_DEF_PTR dev)
{
    int32_t status = 0x01;
    uint32_t count = 0;

    do {
        status = w25qxx_read_status(dev);
        count += 1;
        delay(1000);
        if (status < 0 || count > 100000) {
            io_printf("[norflash] wait ready failed, status=0x%08lx, retry=%lu\r\n",
                      (uint32_t)status, count);
            return -1;
        }
    } while (status & 0x01);

    return 0;
}

/**
 * @brief     set read para
 * @retval    0    success
 * @retval    -1    fail
 */
uint32_t w25qxx_set_read_para(W25QXX_DEF_PTR dev, uint8_t para)
{
    uint32_t ret = FAILURE;
    uint8_t para_temp[1] = {para};
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    /** dw qspi config */
    qspi_config.transfer_mode = TX_ONLY;
    qspi_config.wait_cycles = PARA_DEFAULT;
    qspi_config.inst_len = INST_LEN_DEFAULT;
    qspi_config.addr_len = PARA_DEFAULT;
    qspi_config.transfer_type = INST_AND_ADDR_QSPI;

    /** qspi data paket */
    qspi_pak.cmd = SRP;
    qspi_pak.addr32 = 0U;
    qspi_pak.data_len = 1;
    qspi_pak.data_ptr = para_temp;
    qspi_pak.config = &qspi_config;

    w25qxx_quad_enable(dev);
    if (spi_send_cmd_quad(dev, &qspi_pak) == 0)
    {
        ret = SUCCESS;
    }
    w25qxx_quad_disable(dev);

    return ret;
}


/**
 * @brief    read data from flash
 * @param[in]    address        read start address of spi flash
 * @param[in]    size        read size of spi flash
 * @param[out]    data        data to store the return data
 *
 * @retval    -1        failed in read operation
 * @retval    >=0        data size of data read
 */
int32_t w25qxx_read(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, void *data)
{

    uint8_t local_buf[4];
    DEV_SPI_TRANSFER cmd_xfer;

    uint32_t first = 0;
    uint32_t orig_size = size;

    do
    {
        first = size < g_spi_fifo_len ? size : g_spi_fifo_len;

        local_buf[0] = READ;
        local_buf[1] = (address >> 16) & 0xff;
        local_buf[2] = (address >> 8) & 0xff;
        local_buf[3] = address  & 0xff;

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 4);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, data, 4, first);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd(dev, &cmd_xfer) != 0) {
                return -1;
            }

        size -= first;
        address += first;
        data += first;

    }while(size);

    return orig_size;
}

int32_t w25qxx_read_32(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, void *data)
{

    uint32_t local_buf[1];
    DEV_SPI_TRANSFER cmd_xfer;

    uint32_t first = 0;
    uint32_t orig_size = size;

    do
    {
        first = size < g_spi_fifo_len ? size : g_spi_fifo_len;

        local_buf[0] = READ << 24 | address;

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 4);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, data, 4, first);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd_32(dev, &cmd_xfer) != 0) {
            return -1;
        }

        size -= first;
        address += first;
        data += first;

    }while(size);

    return orig_size;

}

/**
 * @brief    read data from flash by quad spi
 * @param[in]    address        read start address of spi flash
 * @param[in]    size        read size of spi flash
 * @param[out]    data        data to store the return data
 *
 * @retval    -1        failed in read operation
 * @retval    >=0        data size of data read
 */
int32_t w25qxx_quad_read(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, void *data)
{
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    uint32_t first = 0;
    uint32_t orig_size = size;

    /** set wait cycles to 2*/
    //w25qxx_set_read_para(dev, 0x00);

    /** qspi config */
    qspi_config.transfer_mode = RX_ONLY;
    qspi_config.wait_cycles = WAIT_CYCLES_4_CLOCK;
    qspi_config.inst_len = INST_LEN_DEFAULT;
    qspi_config.addr_len = ADDR_LEN_DEFAULT;
    qspi_config.transfer_type = INST_AND_ADDR_QSPI;

    w25qxx_quad_enable(dev);
    do
    {
        first = size < g_spi_fifo_len ? size : g_spi_fifo_len;

        /** qspi data paket */
        qspi_pak.cmd = QPIRE;
        qspi_pak.addr32 = address & 0x00ffffff;
        qspi_pak.data_len = first;
        qspi_pak.data_ptr = (uint8_t *)data;
        qspi_pak.config = &qspi_config;

        if (spi_send_cmd_quad(dev, &qspi_pak) != 0) {
            return -1;
        }

        size -= first;
        address += first;
        data += first;

    }while(size);
    w25qxx_quad_disable(dev);

    return orig_size;

}

/**
 * @brief    read data from flash by quad spi
 * @param[in]    address        read start address of spi flash
 * @param[in]    size           read size of spi flash, word aligned
 * @param[out]    data          data to store the return data
 *
 * @retval    -1        failed in read operation
 * @retval    >=0        data size of data read
 */
int32_t w25qxx_flash_read(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, void *data)
{
    DEV_SPI_READ_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;
    DEV_SPI_PTR spi_flash;
    uint32_t ercd = 0;

    /** qspi config */
    qspi_config.transfer_mode = EEPROM_READ;
    qspi_config.wait_cycles = 0;
    qspi_config.inst_len = INST_LEN_DEFAULT;
    qspi_config.addr_len = ADDR_LEN_DEFAULT;
    qspi_config.transfer_type = INST_AND_ADDR_SPI;

    /** qspi data paket */
    qspi_pak.cmd = READ;

    uint32_t first = 0;
    uint32_t orig_size = size;
    uint32_t align_size = align_up(size, 4);
    
    spi_flash = dw_spi_get_dev(dev->spi_master);

    do
    {
        first = align_size < 1024 ? align_size : 1024; // even 32K(0X8000) is ok

        qspi_pak.addr32 = address & 0x00ffffff;
        qspi_pak.data_len = first>>2;
        qspi_pak.data_ptr = (uint32_t *)data;
        qspi_pak.config = &qspi_config;

        spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID(FLASH_FREQ_DIV_CR8_FLASH_READ));

        /* select device */
        spi_flash->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID((uint32_t)dev->cs));
        ercd = spi_flash->spi_control(SPI_CMD_FLASH_READ, CONV2VOID(&qspi_pak));
        /* deselect device */
        spi_flash->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID((uint32_t)dev->cs));
        spi_flash->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID((uint32_t)dev->spi_freq));

        if (ercd < (first >> 2))
        {
            return -1;
        }

        align_size -= first;
        address += first;
        data += first;

    }while(align_size);

    return orig_size;

}

/**
 * @brief    read data from flash by quad spi with dma
 * @param[in]    address        read start address of spi flash
 * @param[in]    size        read size of spi flash, word aligned
 * @param[out]    data        data to store the return data
 *
 * @retval    -1        failed in read operation
 * @retval    >=0        data size of data read
 */
int32_t w25qxx_quad_dma_read(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, void *data)
{
    uint32_t len = 0;
    uint32_t align_size = align_up(size, 4);
    DEV_DMA_CONFIG dma_config;

    /** set wait cycles to 2*/
    //w25qxx_set_read_para(dev, 0x00);

    /** qspi config */
    dma_config.transfer_mode = RX_ONLY;
    dma_config.wait_cycles = WAIT_CYCLES_4_CLOCK;
    dma_config.inst_len = INST_LEN_DEFAULT;

    /**not use QPI*/
    dma_config.addr_len = ADDR_LEN_32;
    dma_config.transfer_type = INST_SPI_ADDR_QSPI;
    dma_config.spi_addr = address << 8;

    // dma_config.addr_len = ADDR_LEN_DEFAULT;
    // dma_config.transfer_type = INST_AND_ADDR_QSPI;

    /** dma config */
    // In SPI read operation, SPI device acts as source and internal memory acts as a destination device
    dma_config.inst = QPIRE;
    
    // do
    // {
        // first = size < 1024 ? size : 1024; // even 32K(0X8000) is ok

        // dma_config.spi_addr = address & 0x00ffffff;
        dma_config.data_len = align_size >> 2;
        dma_config.axi_addr = (uint32_t)data;

        // w25qxx_quad_enable(dev); // QPI
        len = spi_send_cmd_dma(dev, &dma_config);
        // w25qxx_quad_disable(dev); // exit QPI

        // if(len < (first >> 2)) {
            
        //     return -1;
        // }

    //     size -= first;
    //     address += first;
    //     data += first;

    // }while(size);

    // w25qxx_quad_disable(dev); // QPI

    return len<<2;

    // return orig_size;
}

// In SPI write operation, the SPI device acts as destination and internal memory acts as a source

/**
 * @brief     flash erase in sectors
 *
 * @param[in]    address        erase start address of spi flash
 * @param[in]    size        erase size
 *
 * @retval    -1         failed in erase operation
 * @retval    >=0        sector count erased
 */
int32_t w25qxx_erase(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size)
{
    uint32_t last_address;
    uint32_t count = 0;
    uint8_t local_buf[4];
    DEV_SPI_TRANSFER cmd_xfer;

    // start address of last sector
    last_address = (address + size - 1) & (~(dev->sector_sz - 1));

    // start address of first sector
    address &= ~(dev->sector_sz - 1);

    do {
        if (w25qxx_write_enable(dev) != 0) {
            io_printf("[norflash] sector erase WREN failed, addr=0x%08lx\r\n",
                      address);
            return -1;
        }

        if (w25qxx_wait_ready(dev) != 0) {
            io_printf("[norflash] wait ready before sector erase timeout, addr=0x%08lx\r\n",
                      address);
            return -2;
        }

        local_buf[0] = SE;
        local_buf[1] = (address >> 16) & 0xff;
        local_buf[2] = (address >> 8) & 0xff;
        local_buf[3] =  address & 0xff;

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 4);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd(dev, &cmd_xfer) != 0) {
            io_printf("[norflash] send sector erase failed, addr=0x%08lx\r\n",
                      address);
            return -1;
        }

        address += dev->sector_sz;
        count++;
    } while (address <= last_address);
    // } while (address < last_address); // we only consider sector aligned erase

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] sector erase final wait timeout, last_addr=0x%08lx\r\n",
                  address - dev->sector_sz);
        return -2;
    }

    return (int32_t)count;
}

int32_t w25qxx_erase_block_64(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size)
{
    uint32_t last_address;
    uint32_t count = 0;
    uint8_t local_buf[4];
    DEV_SPI_TRANSFER cmd_xfer;
    
    if(size < NORFLASH_BLOCK_64KB)
    {
        return E_PAR;
    }

    // start address of last BLOCK
    last_address = (address + size - 1) & (~(NORFLASH_BLOCK_64KB - 1));
    // start address of first BLOCK
    address &= ~(NORFLASH_BLOCK_64KB - 1);

    do {
        if (w25qxx_write_enable(dev) != 0) {
            io_printf("[norflash] block64 erase WREN failed, addr=0x%08lx\r\n",
                      address);
            return -1;
        }

        if (w25qxx_wait_ready(dev) != 0) {
            io_printf("[norflash] wait ready before block64 erase timeout, addr=0x%08lx\r\n",
                      address);
            return -2;
        }

        local_buf[0] = BE64;
        local_buf[1] = (address >> 16) & 0xff;
        local_buf[2] = (address >> 8) & 0xff;
        local_buf[3] =  address & 0xff;

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 4);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd(dev, &cmd_xfer) != 0) {
            io_printf("[norflash] send block64 erase failed, addr=0x%08lx\r\n",
                      address);
            return -1;
        }

        address += NORFLASH_BLOCK_64KB;
        count++;
    } while (address <= last_address);

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] block64 erase final wait timeout, last_addr=0x%08lx\r\n",
                  address - NORFLASH_BLOCK_64KB);
        return -2;
    }

    return (int32_t)count;
}

/**
 * @brief    chip erase
 * @retval    0    success
 * @retval    -1    fail
 */
int32_t w25qxx_erase_chip(W25QXX_DEF_PTR dev)
{
    uint8_t local_buf[3];
    DEV_SPI_TRANSFER cmd_xfer;

    if (w25qxx_write_enable(dev) != 0) {
        io_printf("[norflash] WREN failed before chip erase\r\n");
        return -1;
    }

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] wait ready before chip erase timeout\r\n");
        return -2;
    }

    local_buf[0] = CE;

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 1);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer) != 0) {
        io_printf("[norflash] send chip erase failed\r\n");
        return -1;
    }

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] chip erase timeout\r\n");
        return -2;
    }

    return 0;
}

int32_t w25qxx_enable_qe(W25QXX_DEF_PTR dev)
{
    uint8_t local_buf[3];
    DEV_SPI_TRANSFER cmd_xfer;

    int32_t status = 0;
    uint32_t count = 0;

    // status  = w25qxx_read_status_all(dev);
    // return 0;

    if (w25qxx_write_enable(dev) != 0) {
        io_printf("[norflash] WREN failed before QE enable\r\n");
        return -1;
    }

    do{
        if (w25qxx_wait_ready(dev) != 0) {
            io_printf("[norflash] wait ready before QE status write timeout\r\n");
            return -2;
        }

        status  = w25qxx_read_status_all(dev);
        if (status < 0 || count++ > 10000) {
            io_printf("[norflash] read status failed during QE enable, status=0x%08lx, retry=%lu\r\n",
                      (uint32_t)status, count);
            return -1;
        }
        
        local_buf[0] = WRSR;              // write status
        local_buf[1] = (status >> 8) & 0xff;     // write status
        // local_buf[2] = (status & 0xff) & 0x0;   // write status
        local_buf[2] = (status & 0xff) | 0x2;   // write status

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 3);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd(dev, &cmd_xfer) != 0) {
            io_printf("[norflash] write QE status failed\r\n");
            return -1;
        }
    }
    while( ((status>>8) & 0x2) == 0);

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] QE status write timeout\r\n");
        return -2;
    }

    return 0;
}

/**
 * @brief    write data to spi flash
 *
 * @param[in]    address    start address
 * @param[in]    size    data size
 * @param[in]    data    pointer to data
 *
 * @retval    >=0        written bytes number
 * @retval     <0         error
 */
int32_t w25qxx_write(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, const void *data)
{
    DEV_SPI_TRANSFER cmd_xfer;

    uint32_t first = 0;
    uint32_t size_orig = size;

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] wait ready before write timeout, addr=0x%08lx, size=%lu\r\n",
                  address, size_orig);
        return -2;
    }

    first = FLASH_PAGE_SIZE - (address & (FLASH_PAGE_SIZE - 1));

    do {
        // send write enable command to flash
        if (w25qxx_write_enable(dev) != 0) {
            io_printf("[norflash] page program WREN failed, addr=0x%08lx\r\n",
                      address);
            return -1;
        }
        if (w25qxx_wait_ready(dev) != 0) {
            io_printf("[norflash] wait ready before page program timeout, addr=0x%08lx\r\n",
                      address);
            return -2;
        }

        first = first < size ? first : size;

        dev->write_buf[0] = PP;
        dev->write_buf[1] = (address >> 16) & 0xff;
        dev->write_buf[2] = (address >> 8) & 0xff;
        dev->write_buf[3] = address  & 0xff;

        memcpy(&(dev->write_buf[4]), data, first);

        // DEV_SPI_XFER_SET_TXBUF(&data_xfer, data, 0, first);
        // DEV_SPI_XFER_SET_RXBUF(&data_xfer, NULL, 0, 0);
        // DEV_SPI_XFER_SET_NEXT(&data_xfer, NULL);

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, dev->write_buf, 0, 4 + first);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd(dev, &cmd_xfer) != 0) {
            io_printf("[norflash] send page program failed, addr=0x%08lx, len=%lu\r\n",
                      address, first);
            return -1;
        }

        size -= first;
        address += first;
        data += first;
        first = FLASH_PAGE_SIZE;

    } while (size);

    if (w25qxx_wait_ready(dev) != 0) {
        io_printf("[norflash] page program final wait timeout, end_addr=0x%08lx\r\n",
                  address);
        return -2;
    }

    return size_orig;
}

int32_t w25qxx_write_32(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, const void *data)
{
    DEV_SPI_TRANSFER cmd_xfer;

    uint32_t first = 0;
    uint32_t size_orig = size;

    if (w25qxx_wait_ready(dev) != 0) {
        return -2;
    }

    first = FLASH_PAGE_SIZE - (address & (FLASH_PAGE_SIZE - 1));

    do {
        // send write enable command to flash
        if (w25qxx_write_enable(dev) != 0) {
            return -1;
        }
        if (w25qxx_wait_ready(dev) != 0) {
            return -2;
        }

        first = first < size ? first : size;

        dev->write_buf_32[0] = PP << 24 | address;

        memcpy(&(dev->write_buf_32[1]), data, first);

        DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, dev->write_buf_32, 0, 4 + first);
        DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, NULL, 0, 0);
        DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

        if (spi_send_cmd_32(dev, &cmd_xfer) != 0) {
            return -1;
        }

        size -= first;
        address += first;
        data += first;
        first = FLASH_PAGE_SIZE;

    } while (size);

    if (w25qxx_wait_ready(dev) != 0) {
        return -2;
    }

    return size_orig;
}
/**
 * @brief    write data to flash by quad spi
 *
 * @param[in]    address    start address
 * @param[in]    size    data size
 * @param[in]    data    pointer to data
 *
 * @retval    >=0        written bytes number
 * @retval     <0         error
 */
int32_t w25qxx_quad_write(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, const void *data)
{
    DEV_SPI_PAK qspi_pak;
    DEV_QSPI_CONFIG qspi_config;

    uint32_t first = 0;
    uint32_t size_orig = size;

    if (w25qxx_wait_ready(dev) != 0) {
        return -2;
    }

    first = FLASH_PAGE_SIZE - (address & (FLASH_PAGE_SIZE - 1));

    do {
        // send write enable command to flash
        // if (w25qxx_quad_write_enable(dev) != 0) {
        if (w25qxx_write_enable(dev) != 0) {
            return -1;
        }
        if (w25qxx_wait_ready(dev) != 0) {
            return -2;
        }

        first = first < size ? first : size;

        /** dw qspi config */
        qspi_config.transfer_mode = TX_ONLY;
        qspi_config.wait_cycles = PARA_DEFAULT;
        qspi_config.inst_len = INST_LEN_DEFAULT;
        qspi_config.addr_len = ADDR_LEN_DEFAULT;
        qspi_config.transfer_type = INST_AND_ADDR_SPI;

        /**  The first 4 bytes is used for cmd and addr in spi mode*/
        memcpy(&(dev->write_buf[4]), data, first);

        /** qspi data paket */
        qspi_pak.cmd = QPIPP;
        qspi_pak.addr32 = address & 0x00ffffff;
        qspi_pak.data_len = first;
        qspi_pak.data_ptr = &(dev->write_buf[4]);
        qspi_pak.config = &qspi_config;

        // w25qxx_quad_enable(dev);
        /** w25qxx write page only supported in spi mode, not supported QPI, w25qxx_quad_enable*/
        if (spi_send_cmd_quad(dev, &qspi_pak) != 0){
            return FAILURE;
        }
        // w25qxx_quad_disable(dev);

        size -= first;
        address += first;
        data += first;
        first = FLASH_PAGE_SIZE;

    } while (size);

    if (w25qxx_wait_ready(dev) != 0) {
        return -2;
    }

    return (int32_t)(size_orig);
}

/**
 * @brief    write data to flash by quad spi dma
 *
 * @param[in]    address    start address
 * @param[in]    size    data size, word aligned
 * @param[in]    data    pointer to data
 *
 * @retval    >=0        written bytes number
 * @retval     <0         error
 */
int32_t w25qxx_quad_dma_write(W25QXX_DEF_PTR dev, uint32_t address, uint32_t size, const void *data)
{
    DEV_DMA_CONFIG dma_config;

    uint32_t first = 0;
    uint32_t size_orig = size;
    uint32_t align_size = align_up(size, 4);

    if (w25qxx_wait_ready(dev) != 0) {
        return -2;
    }

    first = FLASH_PAGE_SIZE - (address & (FLASH_PAGE_SIZE - 1));

    do {
        // send write enable command to flash
        // if (w25qxx_quad_write_enable(dev) != 0) {
        if (w25qxx_write_enable(dev) != 0) {
            return -1;
        }
        if (w25qxx_wait_ready(dev) != 0) {
            return -2;
        }

        first = first < align_size ? first : align_size;

        /** dw qspi config */
        dma_config.transfer_mode = TX_ONLY;
        dma_config.wait_cycles = PARA_DEFAULT;
        dma_config.inst_len = INST_LEN_DEFAULT;
        dma_config.addr_len = ADDR_LEN_DEFAULT;
        dma_config.transfer_type = INST_AND_ADDR_SPI;

        /**  The first 4 bytes is used for cmd and addr in spi mode*/
        // memcpy(&(dev->write_buf[4]), data, first);

        dma_config.inst = QPIPP;
        dma_config.spi_addr = address & 0x00ffffff;
        dma_config.data_len = first >> 2; //Convert Byte to word
        dma_config.axi_addr = (uint32_t)data;

        spi_send_cmd_dma(dev, &dma_config);

        align_size -= first;
        address += first;
        data += first;
        first = FLASH_PAGE_SIZE;

    } while (align_size);

    if (w25qxx_wait_ready(dev) != 0) {
        return -2;
    }

    return (int32_t)(size_orig);
}

/**
 * @brief    Get NOR flash capacity via JEDEC SFDP (5Ah command) in standard SPI mode.
 *           Parses the SFDP header to locate the JEDEC Basic Flash Parameter Table,
 *           then reads DWORD(4) (Flash Memory Density) to calculate total capacity.
 * @param[in]    dev    pointer to W25QXX_DEF structure
 * @retval    0    failed to read SFDP or invalid signature
 * @retval    >0   flash capacity in bytes
 */
uint32_t w25qxx_get_capacity_by_sfdp(W25QXX_DEF_PTR dev)
{
    uint8_t local_buf[5];
    uint8_t sfdp_buf[256];
    DEV_SPI_TRANSFER cmd_xfer;
    uint32_t density_bits;
    uint32_t bfpt_ptr;
    uint32_t i;
    uint8_t param_id;
    uint8_t nph;

    /* Step 1: Send SFDP command (0x5A) + 3-byte address + 1 dummy byte */
    local_buf[0] = SFDP_CMD;
    local_buf[1] = 0x00;    /* addr[23:16] */
    local_buf[2] = 0x00;    /* addr[15:8]  */
    local_buf[3] = 0x00;    /* addr[7:0]   */
    local_buf[4] = 0xFF;    /* dummy byte (8 clocks) */

    DEV_SPI_XFER_SET_TXBUF(&cmd_xfer, local_buf, 0, 5);
    DEV_SPI_XFER_SET_RXBUF(&cmd_xfer, sfdp_buf, 5, sizeof(sfdp_buf));
    DEV_SPI_XFER_SET_NEXT(&cmd_xfer, NULL);

    if (spi_send_cmd(dev, &cmd_xfer) != 0) {
        return 0;
    }

    /* Step 2: Verify SFDP header signature "SFDP" (0x53 0x46 0x44 0x50) */
    if (sfdp_buf[0] != 0x53 || sfdp_buf[1] != 0x46 ||
        sfdp_buf[2] != 0x44 || sfdp_buf[3] != 0x50) {
        return 0;
    }

    /*
     * Step 3: Iterate parameter headers to find JEDEC BFPT (ID = 0xFF00).
     * SFDP header layout (JESD216B):
     *   [0..3]  Signature "SFDP"
     *   [4]     SFDP Minor Revision
     *   [5]     SFDP Major Revision
     *   [6]     NPH (Number of Parameter Headers minus 1)
     *   [7]     Reserved
     *   [8..]   Parameter Headers, each 8 bytes:
     *             DW0: ID[15:0] | MinorRev[23:16] | MajorRev[31:24]
     *             DW1: Table Pointer (DWORD-aligned byte address, 3 bytes LE)
     */
    nph = sfdp_buf[6] + 1;

    for (i = 0; i < nph; i++) {
        param_id = sfdp_buf[8 + i * 8];

        if (param_id == 0x00 && sfdp_buf[9 + i * 8] == 0xFF) {
            bfpt_ptr = sfdp_buf[12 + i * 8] |
                      ((uint32_t)sfdp_buf[13 + i * 8] << 8) |
                      ((uint32_t)sfdp_buf[14 + i * 8] << 16);

            if (bfpt_ptr + 0x14 <= sizeof(sfdp_buf)) {
                /* BFPT DWORD(4) = Flash Memory Density */
                density_bits = sfdp_buf[bfpt_ptr + 0x10] |
                              ((uint32_t)sfdp_buf[bfpt_ptr + 0x11] << 8) |
                              ((uint32_t)sfdp_buf[bfpt_ptr + 0x12] << 16) |
                              ((uint32_t)sfdp_buf[bfpt_ptr + 0x13] << 24);

                /* bit31=1: density = 2^(bits[30:0]) bits    -> bytes = 2^(N-3) */
                /* bit31=0: density = (value + 1) bits        -> bytes = (N+1)/8 */
                if (density_bits & 0x80000000) {
                    density_bits &= 0x7FFFFFFF;
                    if (density_bits >= 32) return 0;
                    return (1UL << (density_bits - 3));
                } else {
                    return (density_bits + 1) >> 3;
                }
            }
            break;
        }
    }

    /*
     * Fallback: JEDEC BFPT not found. Some vendors (e.g. GigaDevice GD25Qxx)
     * use vendor-specific parameter IDs but follow the same density encoding
     * at a different offset within the parameter table.
     *
     * Try density at offset +0x04 (GD25Qxx-like) and +0x10 (JEDEC BFPT-like)
     * on the first two parameter tables.
     */
    {
        /* clang-format off */
        static const uint8_t try_offsets[] = { 0x04, 0x10 };
        /* clang-format on */
        uint32_t hdr_idx, off_idx;
        uint32_t ptr, off, d;

        for (hdr_idx = 0; hdr_idx < nph && hdr_idx < 2; hdr_idx++) {
            ptr = sfdp_buf[12 + hdr_idx * 8] |
                  ((uint32_t)sfdp_buf[13 + hdr_idx * 8] << 8) |
                  ((uint32_t)sfdp_buf[14 + hdr_idx * 8] << 16);

            if (ptr + 0x14 > sizeof(sfdp_buf)) continue;

            for (off_idx = 0; off_idx < sizeof(try_offsets); off_idx++) {
                off = try_offsets[off_idx];
                d = sfdp_buf[ptr + off] |
                    ((uint32_t)sfdp_buf[ptr + off + 1] << 8) |
                    ((uint32_t)sfdp_buf[ptr + off + 2] << 16) |
                    ((uint32_t)sfdp_buf[ptr + off + 3] << 24);

                if (d == 0xFFFFFFFF || d == 0x00000000) continue;

                if (d & 0x80000000) {
                    uint32_t exp = d & 0x7FFFFFFF;
                    if (exp >= 3 && exp < 32)
                        return (1UL << (exp - 3));
                } else {
                    uint32_t cap = (d + 1) >> 3;
                    if (cap >= (1UL << 20))  /* >= 1 MB is plausible */
                        return cap;
                }
            }
        }
    }

    return 0;
}
