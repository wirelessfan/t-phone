/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_timer.c
Description : DesignWare timer configuration and control.
History:
***************************************************************************/

/***************************** Include Files *********************************/

#include "dw_timer.h"
#include "stddef.h"
#include "dw_clk.h"


/************************** Constant Definitions *****************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/



/******************************************************************************
*
* This function  dw_timer_set
*
* @param	
*	timer_num: 	which timer type timer_name
*	value:	 	the value set to timer
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_set(timer_name timer_num, uint32_t value)
{
	volatile unsigned int *timer_reg = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	if (timer_num >= WDT_TIMER0)
	{
		timer_reg = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num -WDT_TIMER0)*sizeof(PWM_TIMER_CFG));
	}
	else
	{
		timer_reg = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG));
	}

	*timer_reg = value;
		
	return TIMER_SET_OK;
}

/******************************************************************************
*
* This function  dw_timer_load_count2
*
* @param	
*	timer_num: 	which timer type timer_name
*	value:	 	the value set to timer
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_load_count2(timer_name timer_num, uint32_t value)
{
	volatile unsigned int *timer_reg = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}

	timer_reg = (volatile unsigned int *)(DW_TIMER1_LOADCOUNT2 + timer_num*4);

	*timer_reg = value;
		
	return TIMER_SET_OK;
}



/******************************************************************************
*
* This function  dw_timer_start
*
* @param	
*	timer_num: 	which timer type timer_name
*	on:	 		start timer
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_start(timer_name timer_num,bool on)
{
	volatile unsigned int *timer_reg = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	if (timer_num >= WDT_TIMER0)
	{
		timer_reg = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num -WDT_TIMER0)*sizeof(PWM_TIMER_CFG)+0x8);
	}
	else
	{
		timer_reg = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x8);
	}

	if (on)
	{
		*timer_reg |= 1<<xTIMER_ENABLE_Pos;
	}
	else
	{
		*timer_reg &= ~(1<<xTIMER_ENABLE_Pos);
	}
		
	return TIMER_SET_OK;
}
/******************************************************************************
*
* This function  dw_timer_mode_set
*
* @param	
*	timer_num: 	which timer type timer_name
*	mode:	 	type timer_mode
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_mode_set(timer_name timer_num, timer_mode mode)
{
	volatile unsigned int *timer_control = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	if (timer_num >= WDT_TIMER0)
	{
		timer_control = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num-WDT_TIMER0)*sizeof(PWM_TIMER_CFG) +0x8);
	}
	else
	{
		timer_control = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x8);
	}

	

	if (mode == USER_DEFINE)
	{
		*timer_control |= 1<<xTIMER_MODE_Pos;
	}
	else
	{
		*timer_control &= ~(1<<xTIMER_MODE_Pos);
	}
		
	return TIMER_SET_OK;
}

/******************************************************************************
*
* This function  dw_timer_pwm_set
*
* @param	
*	timer_num: 	which timer type timer_name
*	en:	 		pwm mode enable or not; 
*				0x1 (ENABLED): PWM for timer_N_toggle o/p is enabled
*				0x0 (DISABLE): PWM for timer_N_toggle o/p is disabled
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_pwm_set(timer_name timer_num,bool en)
{
	volatile unsigned int *timer_control = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}

	timer_control = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x8);

	if (en)
	{
		*timer_control |= 1<<xTIMER_PWM_Pos;
	}
	else
	{
		*timer_control &= ~(1<<xTIMER_PWM_Pos);
	}
		
	return TIMER_SET_OK;
}
/******************************************************************************
*
* This function  dw_timer_0N100pwm_set
*
* @param	
*	timer_num: 	which timer type timer_name
*	en:	 		pwm mode enable or not; 
*				0x1 (ENABLED): Timer 0% and 100% PWM duty cycle mode is enabled
*				0x0 (DISABLE): Timer 0% and 100% PWM duty cycle mode is disabled
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_0N100pwm_set(timer_name timer_num,bool en)
{
	volatile unsigned int *timer_control = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}

	timer_control = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x8);

	if (en)
	{
		*timer_control |= 1<<xTIMER_0N100PWM_Pos;
	}
	else
	{
		*timer_control &= ~(1<<xTIMER_0N100PWM_Pos);
	}
		
	return TIMER_SET_OK;
}

/******************************************************************************
*
* This function  dw_timer_mask
*
* @param	
*	timer_num: 	which timer type timer_name
*	on:	 		mask int or not 1:mask the timer int .0:unmask
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_mask(timer_name timer_num,bool on)
{
	volatile unsigned int *timer_control = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	

	if (timer_num >= WDT_TIMER0)
	{
		timer_control = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num-WDT_TIMER0)*sizeof(PWM_TIMER_CFG) +0x8);
	}
	else
	{
		timer_control = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x8);
	}

	if (on)
	{
		*timer_control |= 1<<xTIMER_INT_MASK_Pos;
	}
	else
	{
		*timer_control &= ~(1<<xTIMER_INT_MASK_Pos);
	}
		
	return TIMER_SET_OK;
}
/******************************************************************************
*
* This function  dw_timer_int_clear
*
* @param	
*	timer_num: 	which timer type timer_name
*	
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_int_clear(timer_name timer_num )
{
	volatile unsigned int *timer_eoi = NULL;

	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	if (timer_num >= WDT_TIMER0)
	{
		timer_eoi = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num-WDT_TIMER0)*sizeof(PWM_TIMER_CFG) +0xc);
	}
	else
	{
		timer_eoi = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0xc);
	}


	(void)*timer_eoi;
	
	return TIMER_SET_OK;
}
/******************************************************************************
*
* This function  dw_timer_int_status
*
* @param	
*	timer_num: 	which timer type timer_name
*	
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_int_status(timer_name timer_num )
{
	volatile unsigned int *timer_status = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	if (timer_num >= WDT_TIMER0)
	{
		timer_status = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num-WDT_TIMER0)*sizeof(PWM_TIMER_CFG) +0x10);
	}
	else
	{
		timer_status = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x10);
	}

	return  *timer_status;
	

}
/******************************************************************************
*
* This function  dw_timer_current_value
*
* @param	
*	timer_num: 	which timer type timer_name
*	
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_current_value(timer_name timer_num )
{
	volatile unsigned int *timer_value = NULL;


	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}
	if (timer_num >= WDT_TIMER0)
	{
		timer_value = (volatile unsigned int *)(DW_TIMER_WDT_BASE + (timer_num-WDT_TIMER0)*sizeof(PWM_TIMER_CFG) +0x4);
	}
	else
	{
		timer_value = (volatile unsigned int *)(DW_TIMER_PWM_BASE + timer_num*sizeof(PWM_TIMER_CFG) +0x4);
	}


	return  *timer_value;
	

}

/******************************************************************************
*
* This function  dw_timer_gate_set
*
* @param	
*	timer_num: 	which timer type timer_name
*	on:	 		mask int or not 1:mask the timer int .0:unmask
* @return
*			
*
* @note		None
*
*******************************************************************************/
int dw_timer_gate_set(timer_name timer_num,bool on)
{

#if  (CONFIG_CPTOP_VERSION==0x1)	
	volatile unsigned int *timer_gate = NULL;
	if (timer_num >= MAX_TIMER_NAME)
	{
		return CLK_PARAM_ERROR;
	}


	if (timer_num >= WDT_TIMER0)
	{
		timer_gate = (volatile unsigned int *)DW_TIMER_WDT_GATE;
		if (on)
		{
			*timer_gate |= 1<<(timer_num - WDT_TIMER0);
		}
		else
		{
			*timer_gate &= ~(1<<(timer_num - WDT_TIMER0));
		}
	}
	else
	{
		timer_gate = (volatile unsigned int *)DW_TIMER_PWM_GATE;
		if (on)
		{
			*timer_gate |= 1<<timer_num;
		}
		else
		{
			*timer_gate &= ~(1<<timer_num);
		}
	}
	
#endif		
	return TIMER_SET_OK;
}

/******************************************************************************
*
* This function  dw_timer_init
*
* @param	
*	timer_num: 	which timer type timer_name
*	
* @return
*			
*
* @note		None
*
*******************************************************************************/
/*int dw_timer_init(void )
{
	dw_clk_set(TIMER_PWM_CLK_CTRL,0,TIMER_CLK_32K,0);
	dw_timer_gate_set(PWM_TIMER1,1);
	dw_timer_set(PWM_TIMER1,2);
	dw_timer_start(PWM_TIMER1,1);
	
	return TIMER_SET_OK;
}
unsigned int timet_count =0;

void timer0_Handler(void)
{
	//hal_M3toR8_int_set(8);
	//wkup_int_clear();
    //wait(10);
	//wkup_int_clear();

	//NVIC_EnableIRQ(SYS_WKUP_INT);
	dw_timer_int_clear(PWM_TIMER1);
	timet_count++;
	
}*/




