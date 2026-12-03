/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_timer.h
Description : DesignWare timer configuration and control.
History:
***************************************************************************/

#ifndef  _DW_TIMER_H__
#define  _DW_TIMER_H__

#include <stdint.h>
#include <stdbool.h>
#include  "armv7_system.h"


#if  (CONFIG_CPTOP_VERSION==0x1)	
#define  DW_TIMER_PWM_BASE      0x60118000
#define  DW_TIMER_PWM_GATE      0x60104234
#define  DW_TIMER_WDT_GATE      0x60104230
#define  DW_TIMER_WDT_BASE      0x60119000

#else
#define  DW_TIMER_PWM_BASE      0x60108000
#define  DW_TIMER_WDT_BASE      0x60109000

#endif


#define  DW_TIMER_INT_STATUS      DW_TIMER_PWM_BASE + 0xa0
#define  DW_TIMER_EOI      		  DW_TIMER_PWM_BASE + 0xa4
#define  DW_TIMER_RAWINT_STATUS   DW_TIMER_PWM_BASE + 0xa8
#define  DW_TIMER_COMP_VERSION    DW_TIMER_PWM_BASE + 0xac
#define  DW_TIMER1_LOADCOUNT2     DW_TIMER_PWM_BASE + 0xb0
#define  DW_TIMER2_LOADCOUNT2     DW_TIMER_PWM_BASE + 0xb4
#define  DW_TIMER3_LOADCOUNT2     DW_TIMER_PWM_BASE + 0xb8
#define  DW_TIMER4_LOADCOUNT2     DW_TIMER_PWM_BASE + 0xbc
#define  DW_TIMER5_LOADCOUNT2     DW_TIMER_PWM_BASE + 0xc0
#define  DW_TIMER6_LOADCOUNT2     DW_TIMER_PWM_BASE + 0xc4


#define xTIMER_0N100PWM_Pos                4U 
#define xTIMER_PWM_Pos                     3U 
#define xTIMER_INT_MASK_Pos                2U 
#define xTIMER_MODE_Pos                    1U 
#define xTIMER_ENABLE_Pos                  0U 


typedef enum
{
	TIMER_SET_OK	   		= 0x00,
	TIMER_PARAM_ERROR    	= 0x01,

} timer_status;

typedef enum
{
	FREE_RUNNING,
	USER_DEFINE,
	
	MAX_TIMER_mode
} timer_mode;

typedef enum
{
	PWM_TIMER0,
	PWM_TIMER1,
	PWM_TIMER2,
	PWM_TIMER3,
	PWM_TIMER4,
	PWM_TIMER5,
	WDT_TIMER0 = 6,
	WDT_TIMER1,
	WDT_TIMER2,
	WDT_TIMER3,


	MAX_TIMER_NAME	,
	
} timer_name;



typedef struct _PWM_TIMER_CFG
{
    uint32_t load_count;
	uint32_t current_val;
	uint32_t control_reg; 
	uint32_t clear_int;
	uint32_t int_stat;

} PWM_TIMER_CFG;


typedef union
{
  struct
  {
    uint32_t timer_start:1;              	 /*!< bit:  0 timer enable bit */
    uint32_t timer_mode:1;                 /*!< bit:  1 Timer mode 1 user define 0:free running */
    uint32_t int_mask:1;                 /*!< bit:  2 int mask bit 1 interrupt mask 0:int unmask*/
    uint32_t timer_pwm:1;                  /*!< bit: 3  This field is only present when TIM_NEWMODE is enabled */
    uint32_t timer_0n100_pwmen:1;          /*!< bit:  4  This bit is present only when (TIM_0N100_PWM_MODE=1 and TIMER_HAS_TOGGLE_N=1). Otherwise reserved */
	uint32_t reserved:27;				 /*!< bit:  6-16  reserve */
	
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
}PWM_TIMER_CTRL;

int dw_timer_set(timer_name timer_num, uint32_t value);
int dw_timer_load_count2(timer_name timer_num, uint32_t value);
int dw_timer_start(timer_name timer_num,bool on);
int dw_timer_mode_set(timer_name timer_num, timer_mode mode);
int dw_timer_pwm_set(timer_name timer_num,bool en);

int dw_timer_0N100pwm_set(timer_name timer_num,bool en);
int dw_timer_mask(timer_name timer_num,bool on);
int dw_timer_int_clear(timer_name timer_num );
int dw_timer_int_status(timer_name timer_num );
int dw_timer_current_value(timer_name timer_num );
int dw_timer_gate_set(timer_name timer_num,bool on);



#endif
