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
#include "dw_spi_xfer.h"
#include "dw_spi_dev.h"

#include "dw_clk.h"
#include "dev_spi.h"

#include "gpio_pad.h"
#include "platform_config.h"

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
                qspi_clk_cfg(QSPI_FLASH_CLK_CTRL, QSPI_MCLK_250M, QSPI_CLK_200M, 0);
            }
            g_u560_qspi_hw_sel = C_QSPI_FLASH_SEL;
            break;
         case QSPI_SHARE:
             qspi_pad_cfg(QSPI_SHARE, FUNC_SPI);
             qspi_clk_cfg(QSPI_SHARE_CLK_CTRL, QSPI_MCLK_200M, QSPI_CLK_333M, 0);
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
        switch(func)
        {
            case FUNC_SPI:
                gpio_af_set(DIO_0, GPIO_AF_2);
                gpio_af_set(DIO_1, GPIO_AF_2);
                break;
            case FUNC_QSPI:
                gpio_af_set(DIO_0, GPIO_AF_1);
                gpio_af_set(DIO_1, GPIO_AF_1);
                break;
            default:
                break;
        }
    }
}

static void qspi_clk_cfg(clk_name clk_dev, uint32_t mclk, uint32_t wclk, uint32_t clk_div)
{
    dw_clk_set(clk_dev, wclk, clk_div);
    dw_clk_on(clk_dev, 1);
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

void spi_init_after_wakeup(void)
{
    qspi_pad_cfg(QSPI_FLASH, FUNC_SPI);
    qspi_clk_cfg(QSPI_FLASH_CLK_CTRL, QSPI_MCLK_200M, QSPI_CLK_26M, 0);
}