/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_spi_thansfer.c
Description : DesignWare SPI transfer handling.
History:
***************************************************************************/

/******************************************************************************/
/***************************** Include Files **********************************/
/******************************************************************************/
#include <stdlib.h>
#include "basic_types.h"
#include "basic_state.h"
#include "spi.h"
#include "dw_spi_thansfer.h"
#include "dw_spi_dev.h"

#include "dw_clk.h"
#include "dev_spi.h"

#include "gpio_pad.h"
#include "platform_config.h"

/*
 * Local QSPI state: these used to live in a big shared-memory struct, but
 * they are AP-local bookkeeping in this FreeRTOS tree.
 */
#define C_QSPI_FLASH_SEL        0   /* QSPI bus assigned to flash controller */
#define C_QSPI_SHARE_SEL        1   /* QSPI bus assigned to shared controller */
#define C_QPSI_FLASH_INIT_NONE  0   /* Flash HW not yet initialized */
#define C_QPSI_FLASH_INIT_DONE  1   /* Flash HW initialized */

volatile int g_u560_qspi_hw_sel = C_QSPI_FLASH_SEL;
volatile int g_u560_qspi_flash_init_status = C_QPSI_FLASH_INIT_NONE;


/** Set QSPI clk */
static void qspi_clk_cfg(clk_name clk_dev, uint32_t mclk, uint32_t wclk, uint32_t clk_div);

/******************************************************************************/
/************************ Functions Definitions *******************************/
/******************************************************************************/

/**
 * @brief Initialize the SPI communication peripheral.
 * @param desc - The SPI descriptor.
 * @param param - The structure that contains the SPI parameters.
 * @return SUCCESS in case of success, FAILURE otherwise.
 */
int32_t dw_spi_init(struct spi_desc *desc,
         const struct spi_init_param *param)
{
    int32_t ret = SUCCESS;

    if (!param) {
       return FAILURE;
    }
    
    desc->extra = param->extra; // Here is used as dfs
    desc->device_id = param->device_id;
    desc->max_speed_hz = param->max_speed_hz;
    desc->chip_select = param->chip_select;
    desc->mode = param->mode;
    desc->bit_order = param->bit_order;
    desc->platform_ops = param->platform_ops;

    /** Set spi device Platform Para*/
    switch(param->device_id){
         case QSPI_FLASH:
            if (g_u560_qspi_flash_init_status == C_QPSI_FLASH_INIT_NONE)
            {
                qspi_pad_cfg(QSPI_FLASH, FUNC_SPI);
#if (CONFIG_CPTOP_VERSION==0x1)
                qspi_clk_cfg(QSPI_FLASH_CLK_CTRL, QSPI_MCLK_200M, QSPI_CLK_26M, 0);
#elif (CONFIG_CPTOP_VERSION==0x2)
                qspi_clk_cfg(QSPI_FLASH_CLK_CTRL, QSPI_MCLK_250M, QSPI_CLK_200M, 0);
#endif
            }
            g_u560_qspi_hw_sel = C_QSPI_FLASH_SEL;
            break;
         case QSPI_SHARE:
             qspi_pad_cfg(QSPI_SHARE, FUNC_SPI);
#if (CONFIG_CPTOP_VERSION==0x1)
            // qspi_clk_cfg(QSPI_SHARE_CLK_CTRL, QSPI_MCLK_250M, QSPI_MCLK, 0);
            qspi_clk_cfg(QSPI_SHARE_CLK_CTRL, QSPI_MCLK_200M, QSPI_CLK_26M, 0);
#elif (CONFIG_CPTOP_VERSION==0x2)
             qspi_clk_cfg(QSPI_SHARE_CLK_CTRL, QSPI_MCLK_200M, QSPI_CLK_333M, 0);
#endif
            g_u560_qspi_hw_sel = C_QSPI_SHARE_SEL;
            break;
         default:
         break;
      }

    DEV_SPI_PTR dw_spi_ptr = dw_spi_get_dev(param->device_id);
    ret = dw_spi_ptr->spi_open(DEV_MASTER_MODE, param->max_speed_hz);
    if(ret != E_OK && ret != E_OPNED)
    {
         return ret;
    }
    

    return ret;

}

void Spi_InitAfterWakeup(void)
{
    qspi_pad_cfg(QSPI_FLASH, FUNC_SPI);
    qspi_clk_cfg(QSPI_FLASH_CLK_CTRL, QSPI_MCLK_200M, QSPI_CLK_26M, 0);
}

/** Set QSPI pimux reg, change to SPI mode */
void qspi_pad_cfg(uint32_t id, uint32_t func)
{
    uint32_t DIO_0 = 0;
    uint32_t DIO_1 = 0;

    switch(id)
    {
        case QSPI_FLASH:
            DIO_0 = PAD_QSPI_FLASH_DIO_0;
            DIO_1 = PAD_QSPI_FLASH_DIO_1;
            break;
        case QSPI_SHARE:
            DIO_0 = PAD_QSPI_SHARE_DIO_0;
            DIO_1 = PAD_QSPI_SHARE_DIO_1;
            break;
        default:
            break;
    }

    if (DIO_0!=0 && DIO_1!=0)
    {
        // gpio_mode_set(DIO_0,GPIO_MODE_AF,GPIO_PULL_UP,GPIO_HIGH_SLEW_RATE);
        // gpio_mode_set(DIO_1,GPIO_MODE_AF,GPIO_PULL_UP,GPIO_HIGH_SLEW_RATE);
        switch(func)
        {
#if  (CONFIG_CPTOP_VERSION==0x1)
            case FUNC_SPI:
                gpio_af_set(DIO_0, GPIO_AF_2);
                gpio_af_set(DIO_1, GPIO_AF_2);
                break;
            case FUNC_QSPI:
                gpio_af_set(DIO_0, GPIO_AF_1);
                gpio_af_set(DIO_1, GPIO_AF_1);
                break;
#else
            case FUNC_SPI:
                io_out32((uint32_t)(0x6010c000 + 4 * DIO_0), 0x45981);
                io_out32((uint32_t)(0x6010c000 + 4 * DIO_1), 0x45981);
                break;
            case FUNC_QSPI:
                io_out32((uint32_t)(0x6010c000 + 4 * DIO_0), 0x45980);
                io_out32((uint32_t)(0x6010c000 + 4 * DIO_1), 0x45980);
                break;
#endif
            default:
                break;
        }
    }
}

static void qspi_clk_cfg(clk_name clk_dev, uint32_t mclk, uint32_t wclk, uint32_t clk_div)
{
#if  (CONFIG_CPTOP_VERSION==0x1)
    dw_clk_set(clk_dev, mclk, wclk, clk_div);
#else
    dw_clk_set(clk_dev, wclk, clk_div);
#endif

    dw_clk_on(clk_dev, 1);

#if (CONFIG_CPTOP_VERSION==0x1)
    dw_clk_update(clk_dev);
#endif
}

static void dw_spi_xip_disable(void)
{
    io_out32((UINTPTR)CHIP_QSPI2_XIP_EN , 0x0);//disable xip
}

static void dw_spi_xip_enable(void)
{
    io_out32((UINTPTR)CHIP_QSPI2_XIP_EN , 0x1);//enable xip
}

/**
 * @brief Initialize the RF qspi.
 * @return SUCCESS in case of success, FAILURE otherwise.
 */
int32_t dw_qspi_rf_init()
{
    int32_t ret = SUCCESS;

    DEV_SPI_PTR dw_spi_ptr = dw_spi_get_dev(QSPI_RF);

    // Since qspi register addr space is invalid if xip mode is enabled, 
    // diabling xip mode before the qspi register configuration to avoid 
    // configuring qspi registers failed
    //dw_spi_xip_disable();
    
    ret = dw_spi_ptr->spi_control(SPI_CMD_XIP_XFER, NULL);
    if(ret != E_OK && ret != E_OPNED)
    {
         return ret;
    }

    dw_spi_xip_enable();

    // qspi_rf_reset();

    return ret;
}

/**
* @brief Write and read data to/from SPI.
* @param desc - The SPI descriptor.
* @param data - The buffer with the transmitted/received data.
* @param bytes_number - Number of bytes to write/read.
* @return SUCCESS in case of success, FAILURE otherwise.
*/
int32_t dw_spi_write_and_read(struct spi_desc *desc,
                uint8_t *data,
                uint16_t bytes_number)
{
    int32_t  ret;
    uint32_t devid;
	uint32_t cs_line;
    
    ret = SUCCESS;
    devid = desc->device_id;
    cs_line = desc->chip_select;
    
	DEV_SPI_PTR dw_spi_ptr = dw_spi_get_dev(devid);
	DEV_SPI_TRANSFER spi_xfer;
	/* Master and Slave transmit */
	DEV_SPI_XFER_SET_TXBUF(&spi_xfer, data, 0, (data == NULL) ? 0 : bytes_number);
	DEV_SPI_XFER_SET_RXBUF(&spi_xfer, data, 0, (data == NULL) ? 0 : bytes_number);
	DEV_SPI_XFER_SET_NEXT(&spi_xfer, NULL);

    //	uint32_t status = cpu_lock_save();
    ret = dw_spi_ptr->spi_control(SPI_CMD_SET_CLK_MODE, CONV2VOID(desc->mode));
    ret = dw_spi_ptr->spi_control(SPI_CMD_SET_DFS, CONV2VOID(desc->extra));
    ret = dw_spi_ptr->spi_control(SPI_CMD_MST_SET_FREQ, CONV2VOID(desc->max_speed_hz));
	ret = dw_spi_ptr->spi_control(SPI_CMD_MST_SEL_DEV, CONV2VOID(cs_line));
	ret = dw_spi_ptr->spi_control(SPI_CMD_TRANSFER_POLLING, CONV2VOID(&spi_xfer));
	ret = dw_spi_ptr->spi_control(SPI_CMD_MST_DSEL_DEV, CONV2VOID(cs_line));
	//cpu_unlock_restore(status);

    return ret;
}

int32_t dw_spi_remove(struct spi_desc *desc)
{
    int32_t  ret = SUCCESS;
    if(!desc)
         return FAILURE;

    DEV_SPI_PTR dw_spi_ptr = dw_spi_get_dev(desc->device_id);
    ret = dw_spi_ptr->spi_close();
    if(ret != E_OK)
    {
        return ret;
    }

     return SUCCESS;
}


/**
 * @brief SOC platform specific SPI platform ops structure
 */
const struct spi_platform_ops dw_spi_ops= {
	.init = &dw_spi_init,
	.write_and_read = &dw_spi_write_and_read,
	.remove = &dw_spi_remove
};

