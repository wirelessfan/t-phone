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


#if  (CONFIG_CPTOP_VERSION==0x1)
/******************************************************************************
*
* This function  set clk dw_clk_set
*
* @param	
*	clk_dev: 	refer to typedef clk_name 
*	mclk:	 	mclk cfg: if clk_dev more than I2S_CLK_CTRL,the value is 0; 
*				other mclk refer to clk name xxx_mclk_cfg
*	wclk:		wclk cfg: the value is refer to clk name xxx_wclk_cfg
*	clk_div:	when clk is from dbg_clk to usb_clk,use clk_div_cfg type ;if clk_dev from qspi_share to I2S_CLK_CTRL clk div val{0-15}; other value {0-1023};
*				the real effective value is set div val add 1;
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_clk_set(clk_name clk_dev, uint32_t mclk, uint32_t wclk, uint32_t clk_div)
{
	volatile unsigned int *clk_reg = NULL;
	uint32_t reg_clear_val = 0;
	uint32_t reg_set_val = 0;
	uint32_t reg_val = 0;

	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}

	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);
	reg_val = *clk_reg;
	if (clk_dev < DEV_CLK_BASE)
	{
		reg_clear_val = 0xfffff;
		reg_set_val |= mclk << xMCLK_SEL_Pos;
		reg_set_val |= wclk << xWCLK_SEL_Pos;
		reg_set_val |= clk_div <<xWCLK_DIV_Pos;

		reg_val &= reg_clear_val;
		reg_val |= reg_set_val;
	
		*clk_reg = reg_val;
	}
	else if(clk_dev == DEV_CLK_BASE)
	{
		reg_clear_val = 0xfff;
		reg_set_val |= mclk << xMCLK_SEL_Pos;
		reg_set_val |= wclk << xWCLK_SEL_Pos;
		reg_set_val |= clk_div <<xDEV_WCLK_DIV_Pos;

		reg_val &= reg_clear_val;
		reg_val |= reg_set_val;
	
		*clk_reg = reg_val;
	}
	else
	{
		reg_clear_val = 0xfff;

		reg_set_val |= wclk << xDEV_WCLK_SEL_Pos;
		reg_set_val |= clk_div <<xDEV_WCLK_DIV_Pos;

		reg_val &= reg_clear_val;
		reg_val |= reg_set_val;

		*clk_reg = reg_val;
		
	}

	//delay_cycles(5*500);

	return CLK_OK;
}
/******************************************************************************
*
* This function  dw_clk_update use this for update set clk value
*
* @param	
*	clk_dev: 	clk_name 
*
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_clk_update(clk_name clk_dev)
{
	volatile unsigned int *clk_reg = NULL;
	uint32_t reg_set_val = 0;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);
	if (clk_dev < DEV_CLK_BASE)
	{
		reg_set_val |= 1 << xMCLK_UP_Pos;
		reg_set_val |= 1 << xWCLK_UP_Pos;
		reg_set_val |= 1 <<xDIV_UP_Pos;
		*clk_reg |= reg_set_val;
	}
	else
	{
		reg_set_val |= 1 << xDEV_MCLK_UP_Pos;
		reg_set_val |= 1 << xDEV_WCLK_UP_Pos;
		reg_set_val |= 1 <<xDEV_DIV_UP_Pos;
		*clk_reg |= reg_set_val;
		
	}
//	delay_cycles(5*500);
	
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
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	if (on)
	{
		*clk_reg |= 1;
	}
	else
	{
		*clk_reg &= 0xfffffffe;
	}
//	delay_cycles(5*500);	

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
	volatile unsigned int *clk_reg = NULL;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	if (clk_gate_on)
	{
		*clk_reg |= 1 << xCLK_GATE_Pos;
	}
	else
	{
		*clk_reg &= 0xfffffffd;
	}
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
	volatile unsigned int *clk_reg = NULL;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	if (clk_ctrl)
	{
		*clk_reg |= 1 << xCLK_CTRL_Pos;
	}
	else
	{
		*clk_reg &= 0xfffffffb;
	}
	return CLK_OK;
}

/******************************************************************************
*
* This function  dw_pll_sel  pll select func default no config
*
* @param	
*	clk_dev:	clk_name 
*	pll_sel:	pll value
*
* @return
*			
*
* @note 	None
*
*******************************************************************************/

int dw_pll_sel(clk_name clk_dev,uint32_t pll_sel)
{
	volatile unsigned int *clk_reg = NULL;
	uint32_t reg_clear_val = 0;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	reg_clear_val = 0xffffffe7;

	*clk_reg &= reg_clear_val;
	*clk_reg |= pll_sel << xCLK_CTRL_Pos;

	return CLK_OK;
}
/******************************************************************************
*
* This function  dw_vol_chg  voltage change indication  default no config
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

int dw_vol_chg(clk_name clk_dev,bool vol_chg)
{
	volatile unsigned int *clk_reg = NULL;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);

	if (vol_chg)
	{
		*clk_reg |= 1 << xVOL_CHG_Pos;
	}
	else
	{
		*clk_reg &= 0xffffffdf;
	}
	return CLK_OK;
}



/*this function is not complete*/
/******************************************************************************
*
* This function  dw_clk_get  return clk_dev config clk value
*
* @param	
*	clk_dev:	clk_name 
*
* @return	not 0:config clk value   0:not support
*			
*
* @note 	None
*
*******************************************************************************/

uint32_t dw_clk_get(clk_name clk_dev)
{
	volatile unsigned int *clk_reg = NULL;
	uint32_t mclk_reg_val = 0;
	uint32_t wclk_reg_val = 0;
	uint32_t mclk_val = 0;
	uint32_t wclk_val = 0;
	uint32_t wclk_div = 0;
	uint32_t clk_val = 0;
	uint32_t div_val = 0;
	uint32_t div_ref = 0;
	
	if (clk_dev >= MAX_CLK_CTRL)
	{
		return CLK_PARAM_ERROR;
	}
	clk_reg = (volatile unsigned int *)(DW_CLK_CTRL_BASE+clk_dev*8);
	if (clk_dev < DEV_CLK_BASE)
	{
		mclk_reg_val = ((*clk_reg) & 0xf0000000)>>28;
		wclk_reg_val = ((*clk_reg) & 0xf000000)>>24;
		wclk_div = ((*clk_reg) & 0xf00000)>>20;

	}
	else if(clk_dev == DEV_CLK_BASE)
	{
		mclk_reg_val = ((*clk_reg) & 0xf0000000)>>28;
		wclk_reg_val = ((*clk_reg) & 0xf000000)>>24;
		wclk_div = ((*clk_reg) & 0x3ff000)>>12;
		
	}
	else
	{
		wclk_reg_val = ((*clk_reg) & 0xf000000)>>24;
		wclk_div = ((*clk_reg) & 0x3ff000)>>12;

		
	}
	div_val = wclk_div + 1;
	if((wclk_reg_val == CLK_32K)||(wclk_reg_val == CLK_26M))
	{
		if(wclk_reg_val == CLK_32K)
		{
			clk_val = (REF_32K_CLK/div_val)/CLK_DIFF_N;
		}
		else
		{
			div_ref = div_val*CLK_DIFF_N;
			switch(clk_dev){
				case QSPI_SHARE_CLK_CTRL:
				case QSPI_FLASH_CLK_CTRL:
				case UART0_CLK_CTRL:
				case UART1_CLK_CTRL:
				case UART2_CLK_CTRL:
				case UART3_CLK_CTRL:

					div_ref = div_val;
					break;
				}
			clk_val = (REF_26M_CLK/div_ref);
		}

	}
	else
	{
		switch(clk_dev){
		case CP_CLK_CTRL:
		{
			switch(mclk_reg_val){
			case CP_MCLK_500M:
				mclk_val = REF_500M_CLK;
				break;
			case CP_MCLK_600M:
				mclk_val = REF_600M_CLK;
				break;
			case CP_MCLK_750M:
				mclk_val = REF_750M_CLK;
				break;

			}
			if(wclk_reg_val ==QSPI_MCLK)
			{
				wclk_val = mclk_val;
			}
			else
			{
				wclk_val = mclk_val/2;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case HB_CLK_CTRL:
		{
			switch(mclk_reg_val){
			case HB_MCLK_200M:
				mclk_val = REF_200M_CLK;
				break;
			case HB_MCLK_300M:
				mclk_val = REF_300M_CLK;
				break;
			case HB_MCLK_375M:
				mclk_val = REF_375M_CLK;
				break;

			}

			if(wclk_reg_val ==HB_MCLK)
			{
				wclk_val = mclk_val;
			}
			else
			{
				wclk_val = mclk_val/2;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case SOC_TOP_CLK_CTRL:
		{
			switch(mclk_reg_val){
			case TOP_MCLK_200M:
				mclk_val = REF_200M_CLK;
				break;
			case TOP_MCLK_250M:
				mclk_val = REF_250M_CLK;
				break;
			case TOP_MCLK_300M:
				mclk_val = REF_300M_CLK;
				break;
			case TOP_MCLK_375M:
				mclk_val = REF_375M_CLK;
				break;

			}
			if(wclk_reg_val ==TOP_MCLK)
			{
				wclk_val = mclk_val;
			}
			else
			{
				wclk_val = mclk_val/2;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case QSPI_SHARE_CLK_CTRL:
		case QSPI_FLASH_CLK_CTRL:
		{
			switch(mclk_reg_val){
			case QSPI_MCLK_200M:
				mclk_val = REF_200M_CLK;
				break;
			case QSPI_MCLK_250M:
				mclk_val = REF_250M_CLK;
				break;
			case QSPI_MCLK_333M:
				mclk_val = REF_333M_CLK;
				break;

			}
			if(wclk_reg_val ==QSPI_MCLK)
			{
				wclk_val = mclk_val;
			}
			else
			{
				wclk_val = mclk_val/2;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case SDIO0_CLK_CTRL:
		case SDIO1_CLK_CTRL:
		{

			if(wclk_reg_val ==SDIO_MCLK)
			{
				wclk_val = REF_200M_CLK;
			}
			else
			{
				wclk_val = REF_100M_CLK;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case I2S_CLK_CTRL:
		{

			if(wclk_reg_val ==I2S_MCLK)
			{
				wclk_val = REF_100M_CLK;
			}
			else
			{
				wclk_val = REF_50M_CLK;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case UART0_CLK_CTRL:
		case UART1_CLK_CTRL:
		case UART2_CLK_CTRL:
		case UART3_CLK_CTRL:
		{
			if(wclk_reg_val ==UART_CLK_100M)
			{
				wclk_val = REF_100M_CLK;
			}
			else
			{
				wclk_val = REF_50M_CLK;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case I2C0_CLK_CTRL:
		case I2C1_CLK_CTRL:
		case I2C2_CLK_CTRL:
		{
			if(wclk_reg_val ==I2C_CLK_100M)
			{
				wclk_val = REF_100M_CLK;
			}
			else
			{
				wclk_val = I2C_CLK_50M;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case I3C_CLK_CTRL:
		{
			if(wclk_reg_val ==I3C_CLK_100M)
			{
				wclk_val = REF_100M_CLK;
			}
			else
			{
				wclk_val = REF_50M_CLK;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case USIM0_CLK_CTRL:
		case USIM1_CLK_CTRL:
		{
			if(wclk_reg_val ==USIM_CLK_100M)
			{
				wclk_val = REF_100M_CLK;
			}
			else
			{
				wclk_val = REF_50M_CLK;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		case TIMER_WDT_CLK_CTRL:
		case TIMER_PWM_CLK_CTRL:
		{
			if(wclk_reg_val ==TIMER_CLK_100M)
			{
				wclk_val = REF_100M_CLK;
			}
			else
			{
				wclk_val = REF_50M_CLK;
			}
			clk_val = (wclk_val/div_val)/CLK_DIFF_N;
			break;
		}
		default:
			clk_val = 0;
			break;
		}
	}
	return clk_val;
	
}




#else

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
			clk_en = I2C0_EN;
			break;
		case I2C2_CLK_CTRL:
			clk_en = I2C2_EN;
			break;
		case I3C_CLK_CTRL:
			clk_en = I3C_EN;
			break;
		case USIM0_CLK_CTRL:
		{
            clk_en = USIM0_EN;
			break;
		}
		case USIM1_CLK_CTRL:
		{
            clk_en = USIM1_EN;
			break;
		}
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
		case MMU_CLK_CTRL:
		{
			clk_en = 0;
			break;
		}
		case DBG_CLK_CTRL:
		{
			clk_en = DBG_EN;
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
	
	if(clk_en <= TRNG_EN)
	{
		clk_reg = (volatile unsigned int *)DW_CLK_PER2_EN_BASE;
		clk_en_base = 0;
	}
	else if(clk_en <= GPIO_32K_FORCE_EN)
	{
		clk_reg = (volatile unsigned int *)DW_CLK_GLB_EN_BASE;
		clk_en_base = 0x20;
	}
	else if(clk_en <= QSPI_FLASH_EN)
	{
		clk_reg = (volatile unsigned int *)DW_CLK_PER1_EN_BASE;
		clk_en_base = 0x40;
	}
    else if(clk_en <= USIM0_EN)
    {
        clk_reg = (volatile unsigned int *)DW_CLK_CPSS_EN_BASE;
		clk_en_base = 0x50;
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
* This function  dw_pll_sel  pll select func default no config
*
* @param	
*	clk_dev:	clk_name 
*	pll_sel:	pll value
*
* @return
*			
*
* @note 	None
*
*******************************************************************************/

int dw_pll_sel(clk_name clk_dev,uint32_t pll_sel)
{

	return CLK_OK;
}
/******************************************************************************
*
* This function  dw_vol_chg  voltage change indication  default no config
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

int dw_vol_chg(clk_name clk_dev,bool vol_chg)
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

    
    if(clk_en <= TRNG_EN)
    {
        return CLK_OK;
    }
    else if(clk_en <= GPIO_32K_FORCE_EN)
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



#endif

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

uint32_t gMdmPllDbgCnt=0;
uint32_t gMdmPllWaitCnt[64] = {0};
uint32_t gMdmPllRelockCnt = 0;
int dw_pll_relock(dw_pll_regs_t *pll_regs, dw_pll_setting_t *pll_setting )
{
	int  relock = 0;
    int  j;
	int  waitcnt = 0;
    
    
	//!< switch to bypass mode , use 26M
	pll_regs->pll_bypass = 0x1;

	//!< disable pll
	pll_regs->pll_dco_en  = PLL_DCO_DIS | PLL_DIS ;


	//!< set div & frac 
	pll_regs->div_dpre12_divsys9_divn = (pll_setting->div_int_part&PLL_DIVN_MASK)
	                                   |(6<<PLL_DIV_SYS_POS)
									   |(1<<PLL_DIV_PRE_POS);

	pll_regs->foff_fracs4_fracen0 = (pll_setting->div_frac_part<<PLL_FREQ_OFFSET_POS)
	                                |PLL_FRAC_EN;

#if 1
    for(j =0;j<200;j++)//@20260113,for(j =0;j<100;j++)//@20251110,haozhou, patch for fake lockSts, check stsReg too clear!
    {
         __asm volatile( "NOP" );
    }
#endif

	//!< pll en						   
	pll_regs->pll_dco_en  = PLL_EN | PLL_DCO_EN ;

#if 1
    for(j =0;j<200;j++)//@20260119,for(j =0;j<100;j++)//@20251110,haozhou, patch for fake lockSts, check stsReg too clear!
    {   
         __asm volatile( "NOP" );
    }
#endif
	while((pll_regs->pll_status & PLL_READY_CLOCK_MASK) !=PLL_READY_CLOCK_MASK)
	{
		for(j =0;j<300;j++)
		{   
			 __asm volatile( "NOP" );
		}

		waitcnt++;
		if(waitcnt > 100) //for compilor opt margin, 50->800
        {
            gMdmPllDbgCnt++;
			break;
        }
	}

    gMdmPllWaitCnt[gMdmPllRelockCnt&0x3F] = waitcnt;
    gMdmPllRelockCnt++;


	if(pll_regs->pll_status & PLL_READY_CLOCK_MASK) //!< already locked
	{
		pll_regs->pll_bypass = 0; //using dco out as clcok
		relock = 1;
	}


	return relock;

}


