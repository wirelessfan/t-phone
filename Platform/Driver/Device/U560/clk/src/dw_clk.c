/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_clk.c
Description : U560 peripheral clock control.
History:
***************************************************************************/

/***************************** Include Files *********************************/

#include "dw_clk.h"
#include "stddef.h"


/************************** Constant Definitions *****************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/

uint32_t dw_cur_ref_clk_get()
{
	uint32_t clk_val = 0;
	ref_clk_type ref_clk = 0;
	const volatile uint32_t *ref_reg = (const volatile uint32_t *)REF_CLK_REG;
	ref_clk = ((*ref_reg) & 0x600) >> REF_CLK_Pos;

	switch(ref_clk){
		case REF_CLK_38_4M:
			clk_val = REF_38_4M_CLK;
			break;
		case REF_CLK_52M:
			clk_val = REF_52M_CLK;
			break;
		case REF_CLK_76_8M:
			clk_val = REF_76_8M_CLK;
			break;
		default:
			clk_val = REF_26M_CLK;
			break;

		}
	return clk_val;
}


/******************************************************************************
*
* This function  set clk dw_clk_set
*
* @param	
*	clk_dev: 	refer to typedef clk_name 
*	wclk:		wclk cfg: the value is refer to clk name xxx_wclk_cfg
*	clk_div:	clk div val{0-15}, the real effective value is set div val add 1;
*				
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_clk_set(clk_name clk_dev, uint32_t wclk, uint32_t clk_div)
{
	volatile unsigned int *clk_reg = NULL;
	uint32_t reg_set_val = 0;

	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}

	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	reg_set_val |= wclk << xDEV_WCLK_SEL_Pos;
	reg_set_val |= clk_div <<xDEV_WCLK_DIV_Pos;


	*clk_reg = reg_set_val;
		
	return CLK_OK;
}

/******************************************************************************
*
* This function  dw_clk_on use this for open or close clk
*
* @param	
*	clk_dev: 	clk_name 
*	on:			1: clk on ;0:clk off
* @return
*			
*
* @note		None
*
*******************************************************************************/


int dw_clk_on(clk_name clk_dev,bool on)
{
	volatile unsigned int *clk_reg = NULL;
	clk_en_name clk_en = 0;
	int clk_en_base = 0;
	int clk_en_offset = 0;
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	switch(clk_dev)
	{

		case SDIO0_CLK_CTRL:
			clk_en = SDIO0_EN;
			break;
		case SDIO1_CLK_CTRL:
			clk_en = SDIO1_EN;
			break;
		case I2S_CLK_CTRL:
			clk_en = I2S_EN;
			break;
		case UART0_CLK_CTRL:
			clk_en = UART0_EN;
			break;
		case UART1_CLK_CTRL:
			clk_en = UART1_EN;
			break;
		case UART2_CLK_CTRL:
			clk_en = UART2_EN;
			break;
		case UART3_CLK_CTRL:
			clk_en = UART3_EN;
			break;
		case I2C0_CLK_CTRL:
			clk_en = I2C0_EN;
			break;
		case I2C1_CLK_CTRL:
			clk_en = I2C1_EN;
			break;
		case I2C2_CLK_CTRL:
			clk_en = I2C2_EN;
			break;
		case TIMER_WDT0_CLK_CTRL:
		{
			clk_en = WDT_TIMER0_EN;
			break;
		}
		case TIMER_WDT1_CLK_CTRL:
		{
			clk_en = WDT_TIMER1_EN;
			break;
		}
		case TIMER_WDT2_CLK_CTRL:
		{
			clk_en = WDT_TIMER2_EN;
			break;
		}
		case TIMER_WDT3_CLK_CTRL:
		{
			clk_en = WDT_TIMER3_EN;
			break;
		}
		case TIMER_PWM_CLK_CTRL:
		{
			clk_en = PWM_TIMER0_EN;
			break;
		}
		case TIMER_PWM1_CLK_CTRL:
		{
			clk_en = PWM_TIMER1_EN;
			break;
		}
		case TIMER_PWM2_CLK_CTRL:
		{
			clk_en = PWM_TIMER2_EN;
			break;
		}
		case TIMER_PWM3_CLK_CTRL:
		{
			clk_en = PWM_TIMER3_EN;
			break;
		}
		case TIMER_PWM4_CLK_CTRL:
		{
			clk_en = PWM_TIMER4_EN;
			break;
		}
		case TIMER_PWM5_CLK_CTRL:
		{
			clk_en = PWM_TIMER5_EN;
			break;
		}
		case IO_CLK_CTRL:
		{
			clk_en = IOMUX_EN;
			break;
		}
		

		case QSPI_SHARE_CLK_CTRL:
			clk_en = QSPI_SHARE_EN;
			break;
		case QSPI_FLASH_CLK_CTRL:
			clk_en = QSPI_FLASH_EN;
			break;
        case ETH_TX_CLK_CTRL:
            clk_en = ETH_TX_EN;
            break;
		default:
			clk_en = 0xff;
			break;
	}
	if(clk_en == 0xff)
		return CLK_OK;
	
	if(clk_en <= 0x13)	/* 0x13 is the last enable bit in the PER2 register */
	{
		clk_reg = (volatile unsigned int *)DW_CLK_PER2_EN_BASE;
		clk_en_base = 0;
	}
	else if(clk_en <= 0x3C)	/* 0x3C is the last enable bit in the GLB register */
	{
		clk_reg = (volatile unsigned int *)DW_CLK_GLB_EN_BASE;
		clk_en_base = 0x20;
	}
	else if(clk_en <= QSPI_FLASH_EN)
	{
		clk_reg = (volatile unsigned int *)DW_CLK_PER1_EN_BASE;
		clk_en_base = 0x40;
	}

	clk_en_offset = clk_en - clk_en_base;
	if (on)
	{
		*clk_reg |= (1<<clk_en_offset);
	}
	else
	{
		*clk_reg &= ~(1<<clk_en_offset);
	}

	return CLK_OK;
}

uint32_t dw_clk_get(clk_name clk_dev)
{
	volatile unsigned int *clk_reg = NULL;
	uint32_t wclk_reg_val = 0;
	uint32_t wclk_val = 0;
	uint32_t wclk_div = 0;
	uint32_t clk_val = 0;
	uint32_t div_val = 0;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	wclk_reg_val = ((*clk_reg) & 7) >>xDEV_WCLK_SEL_Pos;
	wclk_div = ((*clk_reg) & 0xf0)>>xDEV_WCLK_DIV_Pos;

	div_val = wclk_div + 1;
	switch(clk_dev){
		case UART0_CLK_CTRL:
		case UART1_CLK_CTRL:
		case UART2_CLK_CTRL:
		case UART3_CLK_CTRL:
		{
			switch(wclk_reg_val){
			case UART_CLK_100M:
			{
				wclk_val = REF_100M_CLK;
				break;
			}
			case UART_CLK_96M:
			{
				wclk_val = REF_96M_CLK;
				break;
			}
			case UART_CLK_60M:
			{
				wclk_val = REF_60M_CLK;
				break;
			}
			case UART_CLK_26M:
				wclk_val = REF_26M_CLK;
				break;
			}
			break;
		}
		case QSPI_SHARE_CLK_CTRL:
		case QSPI_FLASH_CLK_CTRL:
		{
			switch(wclk_reg_val){
			case QSPI_CLK_200M:
				wclk_val = REF_200M_CLK;
				break;
			case QSPI_CLK_250M:
				wclk_val = REF_250M_CLK;
				break;
			case QSPI_CLK_333M:
				wclk_val = REF_333M_CLK;
				break;
			case QSPI_CLK_26M:
				wclk_val = REF_26M_CLK;
				break;

			}
			break;
		}
		case I2C0_CLK_CTRL:
		case I2C1_CLK_CTRL:
		case I2C2_CLK_CTRL:
		{
			switch(wclk_reg_val){
			case I2C_CLK_100M:
				wclk_val = REF_100M_CLK;
				break;
			case I2C_CLK_96M:
				wclk_val = REF_96M_CLK;
				break;
			case I2C_CLK_60M:
				wclk_val = REF_60M_CLK;
				break;
			case I2C_CLK_26M:
				wclk_val = REF_26M_CLK;
				break;

			}
			break;
		}
		case SDIO0_CLK_CTRL:
		case SDIO1_CLK_CTRL:
		{
			switch(wclk_reg_val){
			case SDIO_CLK_400M:
				wclk_val = REF_400M_CLK;
				break;
			case SDIO_CLK_200M:
				wclk_val = REF_200M_CLK;
				break;
			case SDIO_CLK_187M:
				wclk_val = REF_187M_CLK;
				break;
			case SDIO_CLK_150M:
				wclk_val = REF_150M_CLK;
				break;
			case I2C_CLK_26M:
				wclk_val = REF_26M_CLK;
				break;

			}
			break;
		}
		default:
			return 0;
	}

	if(wclk_val == REF_26M_CLK)
	{
		wclk_val = dw_cur_ref_clk_get();
		clk_val = wclk_val/div_val;
	}
	else
	{
		clk_val = (wclk_val/div_val)/CLK_DIFF_N;
	}
	

	return clk_val;

}

int dw_clk_update(clk_name clk_dev)
{

	return CLK_OK;
}
/******************************************************************************
*
* This function  dw_clk_gate use this for ctrl gate
*
* @param	
*	clk_dev: 	clk_name 
*	on:			1: Clock gating on ;0:No clock gating
* @return
*			
*
* @note		None
*
*******************************************************************************/


int dw_clk_gate(clk_name clk_dev,bool clk_gate_on)
{

	return CLK_OK;
}


/******************************************************************************
*
* This function  dw_clk_ctrl  clock divided and switch process contro
*
* @param	
*	clk_dev:	clk_name 
*	on: 		1: Under SW control ; 0:Under SW control 
*
* @return
*			
*
* @note 	None
*
*******************************************************************************/

int dw_clk_ctrl(clk_name clk_dev,bool clk_ctrl)
{

	return CLK_OK;
}

/******************************************************************************
*
* This function  dw_clk_cfg use this for open or close clk
*
* @param	
*	clk_dev: 	clk_name 
*	on:			1: clk on ;0:clk off
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_clk_cfg(clk_name clk_dev,bool on)
{
    volatile unsigned int *clk_reg = NULL;
    clk_en_name clk_en = 0;
    int clk_en_base = 0;
    int clk_en_offset = 0;

    if (clk_dev < QSPI_FLASH_CLK_CTRL || clk_dev > ETH_TX_CLK_CTRL)
    {
        return CLK_PARAM_ERROR;
    }

    switch(clk_dev)
    {
        case QSPI_FLASH_CLK_CTRL:
            clk_en = QSPI_FLASH_EN;
            break;
        case ETH_TX_CLK_CTRL:
            clk_en = ETH_TX_EN;
            break;
        default:
            clk_en = 0xff;
            break;
    }

    if(clk_en == 0xff)
        return CLK_OK;

    
    if(clk_en <= 0x13)
    {
        return CLK_OK;
    }
    else if(clk_en <= 0x3C)
    {
        return CLK_OK;
    }
    else if(clk_en <= QSPI_FLASH_EN)
    {
        clk_reg = (volatile unsigned int *)DW_CLK_PER1_EN_CFG1;
        clk_en_base = 0x40;
    }

    clk_en_offset = (clk_en - clk_en_base) * 2;

    if (on)
    {
        *clk_reg |= (1<<clk_en_offset);
    }
    else
    {
        *clk_reg &= ~(1<<clk_en_offset);
    }

    return CLK_OK;
}

/******************************************************************************
*
* This function  dw_clk_stat_get  return clk_stat reg value
*
* @param	
*	clk_dev:	clk_name 
*	vol_chg:	
*
* @return
*			
*
* @note 	None
*
*******************************************************************************/
CLK_STAT_Type dw_clk_stat_get(clk_stat_name clk_dev)
{
	CLK_STAT_Type *clk_reg = NULL;
	clk_reg = (CLK_STAT_Type *)(DW_CLK_STAT_BASE+clk_dev*8);

	return *clk_reg;
}
