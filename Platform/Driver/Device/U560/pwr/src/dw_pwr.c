/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_pwr.c
Description : U560 power domain control.
History:
***************************************************************************/

/***************************** Include Files *********************************/

#include "dw_pwr.h"
#include "stddef.h"
//#include "portmacro.h"
//#include "cm3_sleep.h"
#define HW_REG32(addr) (*(volatile uint32_t*)(addr))

/************************** Constant Definitions *****************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/





/******************************************************************************
*
* This function  dw_pwr_on use this for open or close dev pwr
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			1: pwr on ;0:pwr off
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_pwr_on_req(pwr_name pwr_dev,bool on)
{
#if 1
    volatile uint32_t *pwr_reg = NULL;
    uint32_t reg_val = 0;
    if (pwr_dev >= MAX_PWR_CTRL)
    {
        return PWR_PARAM_ERROR;
    }

//  portENTER_CRITICAL();
    pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);
    reg_val = *pwr_reg;
    if (on)
    {
        reg_val &= ~(0xff << xPWR_PU_DLY_Pos);
        reg_val |= (0x0f << xPWR_PU_DLY_Pos);
        reg_val |= 1<<xPWR_SW_PWR_REQ_Pos;

        reg_val |= 1<<xPWR_IDLE_DIS_Pos;
        reg_val |= 1<<xPWR_TO_DIS_Pos;      
    }
    else
    {
        reg_val &= ~(1<<xPWR_SW_PWR_REQ_Pos);
        //cm3_soc_pcu_print();
    }
    *pwr_reg = reg_val;

//  portEXIT_CRITICAL();
#endif
    return PWR_OK;
}

int dw_pwr_on_req_cpss(pwr_name pwr_dev,bool on)
{
#if 1
    volatile uint32_t *pwr_reg = NULL;
    uint32_t reg_val = 0;
    if (pwr_dev >= MAX_PWR_CTRL)
    {
        return PWR_PARAM_ERROR;
    }

    //  portENTER_CRITICAL();
    pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);
    reg_val = *pwr_reg;
    if (on)
    {

        reg_val &= ~(0xff << xPWR_PU_DLY_Pos);
        reg_val |= (0x0f << xPWR_PU_DLY_Pos);
        reg_val |= 1<<xPWR_SW_PWR_REQ_Pos;

    }
    else
    {

        reg_val |= (1<<xPWR_TO_DIS_Pos);//@20250318, 1:timeout disable
#if 0
        reg_val &= ~(1<<xPWR_IDLE_DIS_Pos);//@20250318, 1:force poweroff; 0:wait IP idle
#else
        reg_val |= (1<<xPWR_IDLE_DIS_Pos);//@20250318, 1:force poweroff; 0:wait IP idle
#endif
        reg_val &= ~(1<<xPWR_SW_PWR_REQ_Pos);
        //cm3_soc_pcu_print();
    }
    *pwr_reg = reg_val;

//  portEXIT_CRITICAL();
#endif
	return PWR_OK;
}

int dw_pwr_on_req_with_csysreq_cd_clk(pwr_name pwr_dev,bool on)
{
#if 1
    volatile uint32_t *pwr_reg = NULL;
    uint32_t reg_val = 0;

    if (pwr_dev >= MAX_PWR_CTRL)
    {
        return PWR_PARAM_ERROR;
    }


    //  portENTER_CRITICAL();
    pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);
    reg_val = *pwr_reg;
    if (on)
    {

        reg_val &= ~(0xff << xPWR_PU_DLY_Pos);
        reg_val |= (0x0f << xPWR_PU_DLY_Pos);
        reg_val |= 1<<xPWR_SW_PWR_REQ_Pos;

    }
    else
    {

        reg_val |= (1<<xPWR_TO_DIS_Pos);//@20250318, 1:timeout disable
#if 0
        reg_val &= ~(1<<xPWR_IDLE_DIS_Pos);//@20250318, 1:force poweroff; 0:wait IP idle
#else
        reg_val |= (1<<xPWR_IDLE_DIS_Pos);//@20250318, 1:force poweroff; 0:wait IP idle
#endif
        reg_val &= ~(1<<xPWR_SW_PWR_REQ_Pos);
    }
    *pwr_reg = reg_val;

//  portEXIT_CRITICAL();
#endif
	return PWR_OK;
}


/******************************************************************************
*
* This function  dw_pwr_hw_autopg_en Power Auto-gating by HW enable 
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			1: enabled ;0: Disabled
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_hw_autopg_en(pwr_name pwr_dev,bool on)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	if (on)
	{
		*pwr_reg |= 1 << xPWR_HW_AUTOPG_EN_Pos;
	}
	else
	{
		*pwr_reg &= ~(1 << xPWR_HW_AUTOPG_EN_Pos);
	}
	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_cdmp_en Core dump power request enable 
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			1: enabled ;0: Disabled
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_cdmp_en(pwr_name pwr_dev,bool on)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	if (on)
	{
		*pwr_reg |= 1 << xPWR_CDMP_EN_Pos;
	}
	else
	{
		*pwr_reg &= ~(1 << xPWR_CDMP_EN_Pos);
	}
	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_cdmp_en IP idle disable  
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			0: Enabled 1: disabled
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_idle_dis(pwr_name pwr_dev,bool on)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	if (on)
	{
		*pwr_reg |= 1 << xPWR_IDLE_DIS_Pos;
	}
	else
	{
		*pwr_reg &= ~(1 << xPWR_IDLE_DIS_Pos);
	}
	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_to_dis Power off after time out disable 
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			0: Enabled 1: disabled
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_to_dis(pwr_name pwr_dev,bool on)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	if (on)
	{
		*pwr_reg |= 1 << xPWR_TO_DIS_Pos;
	}
	else
	{
		*pwr_reg &= ~(1 << xPWR_TO_DIS_Pos);
	}
	return PWR_OK;
}
/******************************************************************************
*
* This function  dw_pwr_to Counted on reference clock cycles after idle request active.  
*
* @param	
*	pwr_dev: 	pwr_name 
*	to_val:		CNT= 2^to (0-f)
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_to(pwr_name pwr_dev,uint32_t to_val)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	*pwr_reg &= ~(0xf << xPWR_TO_Pos);
	
	*pwr_reg |= to_val << xPWR_TO_Pos;

	return PWR_OK;
}
/******************************************************************************
*
* This function  dw_pwr_mem_sleep   Memory sleep control .  
*
* @param	
*	pwr_dev: 	pwr_name 
*	to_val:		00:no slepp;01:slepp;10:deep sleep
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_sofr_reset(pwr_name pwr_dev,uint32_t reset)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	*pwr_reg &= ~(0x3 << xPWR_PAD_SOFT_RESET_Pos);
	
	*pwr_reg |= reset << xPWR_PAD_SOFT_RESET_Pos;

	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_pu_dly   Power on process delay on every stage,counted on reference clock cycles.
*
* @param	
*	pwr_dev: 	pwr_name 
*	pu_dly:		(0-0xff)
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_pu_dly(pwr_name pwr_dev,uint32_t pu_dly)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	*pwr_reg &= ~(0xff << xPWR_PU_DLY_Pos);
	
	*pwr_reg |= pu_dly << xPWR_PU_DLY_Pos;

	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_pd_l1y   Power off process delay on every stage,counted on reference clock cycles.
*
* @param	
*	pwr_dev: 	pwr_name 
*	pd_l1y:		(0-0xff)
* @return
*			
*
* @note		None
*
*******************************************************************************/

int dw_pwr_pd_l1y(pwr_name pwr_dev,uint32_t pd_l1y)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if (pwr_dev >= MAX_PWR_CTRL)
	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	*pwr_reg &= ~(0xff << xPWR_PU_DLY_Pos);
	
	*pwr_reg |= pd_l1y << xPWR_PU_DLY_Pos;

	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_dlsp_dis System deep sleep doesn't wait for modem top ack
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			0: Enabled 1: disabled
* @return
*		shifou xuyao peizhi ?	
*
* @note		None
*
*******************************************************************************/

int dw_pwr_dlsp_dis(pwr_name pwr_dev,bool on)
{
	volatile uint32_t *pwr_reg = NULL;

	if ((pwr_dev >= MAX_PWR_CTRL)||(pwr_dev <PER1_PWR_CTRL))

	{
		return PWR_PARAM_ERROR;
	}
	pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

	if (on)
	{
		*pwr_reg |= 1 << xPWR_DSLP_DIS_Pos;
	}
	else
	{
		*pwr_reg &= ~(1 << xPWR_DSLP_DIS_Pos);
	}
	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_pwr_rst_release C0 reset release control after power up:
*
* @param	
*	pwr_dev: 	pwr_name 
*	on:			0: no release 1: release
* @return
*		
*
* @note		None
*
*******************************************************************************/

int dw_pwr_rst_release(pwr_name pwr_dev,bool on)
{
	volatile uint32_t *pwr_reg = NULL;
	
	if ((pwr_dev == CP_C0_PWR_CTRL)||(pwr_dev == CP_C1_PWR_CTRL))
	{

		pwr_reg = (volatile uint32_t *)(DW_PWR_CTRL_BASE+pwr_dev*8);

		if (on)
		{
			*pwr_reg |= 1 << xPWR_RST_RELEASE_Pos;
		}
		else
		{
			*pwr_reg &= ~(1 << xPWR_RST_RELEASE_Pos);
		}
	}
	else
	{
		return PWR_PARAM_ERROR;
	}
	
	return PWR_OK;
}

/******************************************************************************
*
* This function  dw_clk_stat_get  return clk_stat reg value
*
* @param	
*	pwr_dev:	pwr_stat_name 
*
* @return
*			
*
* @note 	None
*
*******************************************************************************/

PWR_STAT_Type dw_pwr_stat_get(pwr_stat_name pwr_dev)
{
	volatile uint32_t *pwr_reg = NULL;
	pwr_reg = (volatile uint32_t *)(DW_PWR_STAT_BASE+pwr_dev*8);

	return (PWR_STAT_Type)(*pwr_reg);
}
