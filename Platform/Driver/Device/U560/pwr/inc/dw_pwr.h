/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_pwr.h
Description : U560 power domain control.
History:
***************************************************************************/

#ifndef  _DW_PWR_H__
#define  _DW_PWR_H__

#include <stdint.h>
#include <stdbool.h>
#include  "armv7_system.h"



#define xPWR_SW_PWR_OFF_Pos               	31U 
/* only CP0_PWR_CTRL and CP0_PWR_CTRL*/

#define xPWR_RST_RELEASE_Pos				27U 

#define xPWR_DSLP_DIS_Pos					27U    
#define xPWR_PD_DLY_Pos						19U    
#define xPWR_PU_DLY_Pos						11U 
#define xPWR_PON_ACK_BYPASS_Pos             10U 
#define xPWR_PAD_SOFT_RESET_Pos             9U 
#define xPWR_TO_Pos                       	5U 
#define xPWR_TO_DIS_Pos                     4U 
#define xPWR_IDLE_DIS_Pos                   3U
#define xPWR_CDMP_EN_Pos                    2U 
#define xPWR_HW_AUTOPG_EN_Pos               1U 
#define xPWR_SW_PWR_REQ_Pos               	0U 

#define xPWR_STA_RDY_Pos                    1U 

typedef enum
{
	PWR_OK	   			= 0x00,
	PWR_PARAM_ERROR    	= 0x01,

	
} PWR_status;


typedef union
{
  struct
  {
    uint32_t sw_pwr_req:1;               /*!< bit:1 Power request by SW ; 0:power off 1:power on*/
    uint32_t hw_autopg_en:1;             /*!< bit:  1 Power Auto-gating by HW enable  0: Disabled; 1: Enabled */
    uint32_t cdmp_en:1;                  /*!< bit:  2  Core dump power request enable 0: Disabled; 1: Enabled */
    uint32_t idle_dis:1;                 /*!< bit: 3 IP idle disable  0: Enabled 1: disabled*/
    uint32_t to_dis:1;                   /*!< bit:  4  Power off after time out disable 0: Enabled: wait IP idle or TO;1: Disabled, wait IP idle */
	uint32_t to:4;				 		 /*!< bit:  5-8  Counted on reference clock cycles after idle request active. CNT= 2^to */
	uint32_t soft_reset:1;                /*!< bit: 9  Memory sleep control 00:no slepp;01:slepp;10:deep sleep */
	uint32_t ack_bypass:1;				 /*!< bit: 10 	pd_soft_rst */
	uint32_t pu_dly:8;                   /*!< bit: 11-18  Power up delay */
	uint32_t pd_l1y:8;                   /*!< bit: 19-26  Power down delay  */
	uint32_t dlsp_dis:1;				 /*!< bit: 27 dslp ack disable when cp this bit is rst_release 0:not release; 1:release  */
	uint32_t reserve:4;                  /*!< bit: 28-31  reserved */
	
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
} DEV_PWR_CTRL_Type;




typedef union
{
  struct
  {

	uint32_t pon:1;					/*!< bit: 0 Power request to IP  0:  Power off 1:  Power on */
	uint32_t rdy:1;					/*!< bit: 1  IP power on ready indication */
	uint32_t idle:1;				/*!< bit:  2  IP in idle */
	uint32_t idle_req:1;			/*!< bit:  3  IP idle request */
	uint32_t idle_ack:1;			/*!< bit:  4  IP acknowledge on idle request  */
	uint32_t hw_pwr_req:1;          /*!< bit: 5  Power request from IP HW, act as power auto gating */	
	uint32_t cdmp_pwr_req:1;		/*!< bit: 6  Power on request for core dump  */
	uint32_t clk_req:1;				/*!< bit: 7  IP Clock on request upon power up  */
	uint32_t rst_req:1;			/*!< bit: 8  IP Reset request upon power up */
	uint32_t mem_sd:1;				/*!< bit: 9  Memory power status 0: Power on; 1: Power off */
	uint32_t pwr_req:1;				/*!< bit: 10  Power request (drive from HW/SW/CDMP/SYS) */
	uint32_t pwr_off:1;				/*!< bit: 11  Power Off status from FSM 0: Off not completed. 1: Off completed.  */
	uint32_t pwr_stat:4;			/*!< bit: 12-15  Power FSM status  */
	uint32_t to_stat:1;				/*!< bit: 16  Power HS timeout stat  */
	
	uint32_t reserved:15;				 /*!< bit:  17-31  reserve */
				
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
} PWR_STAT_Type;


#if  (CONFIG_CPTOP_VERSION==0x1)

#define  DW_PWR_CTRL_BASE      0x60104000
#define  DW_PWR_STAT_BASE      0x60104004




typedef enum
{
	DBG_PWR_CTRL		= 0x00,
	CP_SS_PWR_CTRL    	= 0x01,
	CP_C0_PWR_CTRL		= 0x02,
	CP_C1_PWR_CTRL		= 0x03,
	PER2_PWR_CTRL		= 0x04,
	PER1_PWR_CTRL		= 0x05,
	HB_PWR_CTRL			= 0x06,
	LP4_PWR_CTRL		= 0x07,
	AP_PWR_CTRL			= 0x08,


	MAX_PWR_CTRL		= 0x09,
	
} pwr_name;
	

typedef enum
{
	DBG_PWR_STAT		= 0x00,
	CP_SS_PWR_STAT    	= 0x01,
	CP_C0_PWR_STAT		= 0x02,
	CP_C1_PWR_STAT		= 0x03,
	PER2_PWR_STAT		= 0x04,
	PER1_PWR_STAT		= 0x05,
	HB_PWR_STAT			= 0x06,
	LP4_PWR_STAT		= 0x07,
	AP_PWR_STAT			= 0x08,


	MAX_PWR_STAT		= 0x09,

	
} pwr_stat_name;

typedef enum
{
    SOC_CSYSREQ_CD_CLK_POS      = 0x00,
    CP_CSYSREQ_CD_CLK_POS       = 0x01,
    PER2_CSYSREQ_CD_CLK_POS     = 0x02,
    PER1_CSYSREQ_CD_CLK_POS     = 0x03,
    PER0_CSYSREQ_CD_CLK_POS     = 0x04
}nic_csysreq_cd_clk_pos;

typedef enum
{
    PERx_DISABLE_SLEEP          = 0x00,
    PERx_ENABLE_SLEEP
}perx_sleep_vote;

typedef enum
{
    PER1_SLEEP_VOTE_USB_POS     = 0x00,
    PER1_SLEEP_VOTE_ETH_POS,
    PER1_SLEEP_VOTE_QSPI
}per1_sleep_vote_pos;


typedef enum
{
    PER1_MODULE_USB             = 0x00
}per1_module_dev;

typedef enum
{
    PER1_USB_VOTE_SET_OPS       = 0x00
}per1_sw_vote_set_pos;

typedef enum
{
    PER1_USB_VOTE_CLR_OPS       = 0x00
}per1_sw_vote_clr_pos;



#else
#define  DW_PWR_CTRL_BASE      0x60118000
#define  DW_PWR_STAT_BASE      0x60118004

typedef enum
{
	DBG_PWR_CTRL		= 0x00,
	CP_SS_PWR_CTRL    	= 0x01,
	CP_C0_PWR_CTRL		= 0x02,
	CP_C1_PWR_CTRL		= 0x03,
	USB_PWR_CTRL		= 0x04,
	PER1_PWR_CTRL		= 0x05,
	HB_PWR_CTRL			= 0x06,
	PER0_PWR_CTRL		= 0x07,
	LP4_PWR_CTRL		= PER0_PWR_CTRL,	
	AP_PWR_CTRL			= 0x08,
	MDM_TOP_PWR_CTRL	= 0x09,
	MDM_BP_PWR_CTRL		= 0x0A,
	MDM_CPT_PWR_CTRL	= 0x0B,
	MDM_DEM_PWR_CTRL	= 0x0C,
	MDM_PC_PWR_CTRL		= 0x0D,
	MDM_PF_PWR_CTRL		= 0x0E,
	MDM_UL_PWR_CTRL		= 0x0F,
	RF_SS_PWR_CTRL		= 0x10,
	


	MAX_PWR_CTRL		= 0x11,
	
} pwr_name;
	

typedef enum
{
	DBG_PWR_STAT		= 0x00,
	CP_SS_PWR_STAT    	= 0x01,
	CP_C0_PWR_STAT		= 0x02,
	CP_C1_PWR_STAT		= 0x03,
	USB_PWR_STAT		= 0x04,
	PER1_PWR_STAT		= 0x05,
	HB_PWR_STAT			= 0x06,
	PER0_PWR_STAT		= 0x07,
	AP_PWR_STAT			= 0x08,
	MDM_TOP_PWR_STAT	= 0x09,
	MDM_BP_PWR_STAT 	= 0x0A,
	MDM_CPT_PWR_STAT	= 0x0B,
	MDM_DEM_PWR_STAT	= 0x0C,
	MDM_PC_PWR_STAT 	= 0x0D,
	MDM_PF_PWR_STAT 	= 0x0E,
	MDM_UL_PWR_STAT 	= 0x0F,
	RF_SS_PWR_STAT		= 0x10,


	MAX_PWR_STAT		= 0x11,

	
} pwr_stat_name;

#endif
int dw_pwr_on_req(pwr_name pwr_dev,bool on);
int dw_pwr_on_req_cpss(pwr_name pwr_dev,bool on);

#endif
