/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_clk.h
Description : U560 peripheral clock control.
History:
***************************************************************************/

#ifndef  _DW_CLK_H__
#define  _DW_CLK_H__

#include <stdint.h>
#include <stdbool.h>
#include  "armv7_system.h"

#if  (CONFIG_CPTOP_VERSION==0x1)
#define CLK_DIFF_N		1
#else
#define CLK_DIFF_N		1    //@tingting change 10->1 after chip back 2025/08/25
#endif



#define DIV_RATIO(DIV)   ((DIV)-1)   


/*define clk value*/
#define REF_32K_CLK			32000
#define REF_26M_CLK			26000000
#define REF_50M_CLK			50000000
#define REF_60M_CLK			60000000
#define REF_96M_CLK			96660000


#define REF_100M_CLK		100000000
#define REF_125M_CLK		125000000
#define REF_150M_CLK		150000000
#define REF_187M_CLK		187500000

#define REF_200M_CLK		200000000
#define REF_250M_CLK		250000000
#define REF_300M_CLK		300000000
#define REF_333M_CLK		333000000
#define REF_375M_CLK		375000000
#define REF_400M_CLK		400000000
#define REF_500M_CLK		500000000
#define REF_600M_CLK		600000000
#define REF_750M_CLK		750000000
#define REF_800M_CLK		800000000
#define REF_1000M_CLK		1000000000

#define REF_38_4M_CLK		38400000
#define REF_52M_CLK			52000000
#define REF_76_8M_CLK		76800000


#define CLK_32K	1
#define CLK_26M	2

#define REF_CLK_REG   	 	 0x6011c1dc
#define REF_CLK_Pos   	 	 0x9


typedef enum
{
	CLK_OK	   			= 0x00,
	CLK_PARAM_ERROR    	= 0x01,

} clk_status;

typedef enum
{
	QSPI_MCLK_200M		= 0x1,		/*200M clk*/
	QSPI_MCLK_250M		= 0x2,		/*250M clk*/
	QSPI_MCLK_333M		= 0x4,		/*333M clk*/

}qspi_mclk_cfg;

typedef enum
{
	SDIO_MCLK_200M 		= 0x8,		/*200M clk*/
	SDIO_MCLK_MAX	    = 0x08,
}sdio_mclk_cfg;

typedef enum
{
	CP_MCLK_500M 		= 0x1,		/*500M clk*/
	CP_MCLK_600M 		= 0x2,		/*600M clk*/
	CP_MCLK_750M		= 0x4,		/*750M clk*/
	CP_MCLK_MAX			= 0x8,		/*none clk*/
}cp_mclk_cfg;

typedef enum
{
	CLK_NO_DIV          = 0x0,
	CLK_DIV_2			= 0x2,		/*div 2*/
	CLK_DIV_3			= 0x3,		/*div 3*/
	CLK_DIV_4			= 0x4,		/*div 4*/
	CLK_DIV_6			= 0x6,  	/*div 6*/
}clk_div_cfg;

#define xMCLK_SEL_Pos                      28U    
#define xWCLK_SEL_Pos                      24U 
#define xWCLK_DIV_Pos                      20U 


#if  (CONFIG_CPTOP_VERSION==0x1)



#define  DW_CLK_CTRL_BASE      0x60104100
#define  DW_CLK_STAT_BASE      0x60104104

#define xMCLK_UP_Pos                       19U 
#define xWCLK_UP_Pos                       18U 
#define xDIV_UP_Pos                   	   17U 

#define xVOL_CHG_Pos                       5U 
#define xPLL_SEL_Pos                       3U 
#define xCLK_CTRL_Pos                      2U 
#define xCLK_GATE_Pos                      1U 

#define xDEV_WCLK_SEL_Pos                  24U 
#define xDEV_WCLK_DIV_Pos                  12U 
#define xDEV_MCLK_UP_Pos                   11U
#define xDEV_WCLK_UP_Pos                   10U 
#define xDEV_DIV_UP_Pos                    9U 

#define DEV_CLK_BASE 0x0e




typedef enum
{
	DBG_CLK_CTRL		= 0x00,
	CP_CLK_CTRL    		= 0x01,
	AP_CLK_CTRL			= 0x02,
	I3C_CLK_CTRL		= 0x03,
	PER1_CLK_CTRL		= 0x04,
	HB_CLK_CTRL			= 0x05,
	LP4_CLK_CTRL		= 0x06,
	SOC_TOP_CLK_CTRL	= 0x07,
	QSPI_FLASH_CLK_CTRL	= 0x08,
	USB_20_CLK_CTRL		= 0x09,
	RGMII_CLK_CTRL		= 0x0a,
	QSPI_SHARE_CLK_CTRL	= 0x0b,
	SDIO0_CLK_CTRL		= 0x0c,
	per2_CLK_CTRL		= 0x0d,
	I2S_CLK_CTRL		= 0x0e,
	I2C0_CLK_CTRL		= 0x0f,
	I2C1_CLK_CTRL		= 0x10,
	I2C2_CLK_CTRL		= 0x11,
	UART0_CLK_CTRL		= 0x12,
	UART1_CLK_CTRL		= 0x13,
	UART2_CLK_CTRL		= 0x14,
	UART3_CLK_CTRL		= 0x15,
	SDIO1_CLK_CTRL		= 0x16,
	USIM0_CLK_CTRL		= 0x17,
	USIM1_CLK_CTRL		= 0x18,
	TIMER_WDT_CLK_CTRL	= 0x19,
    TIMER_WDT0_CLK_CTRL = TIMER_WDT_CLK_CTRL,
    TIMER_WDT1_CLK_CTRL = TIMER_WDT_CLK_CTRL,    
    TIMER_WDT2_CLK_CTRL = TIMER_WDT_CLK_CTRL,     
    TIMER_WDT3_CLK_CTRL = TIMER_WDT_CLK_CTRL,        
	TIMER_PWM_CLK_CTRL	= 0x1A,

	MAX_CLK_CTRL		= 0x21,
	
} clk_name;
	

typedef enum
{
	DBG_CLK_STAT		= 0x00,
	CP_CLK_STAT    		= 0x01,
	AP_CLK_STAT			= 0x02,
	PER2_CLK_STAT		= 0x03,
	PER1_CLK_STAT		= 0x04,
	HB_CLK_STAT			= 0x05,
	LP4_CLK_STAT		= 0x06,
	SOC_TOP_CLK_STAT	= 0x07,
	QSPI_FLASH_CLK_STAT	= 0x08,
	USB_20_CLK_STAT		= 0x09,
	RGMII_CLK_STAT		= 0x0a,
	QSPI_SHARE_CLK_STAT	= 0x0b,
	SDIO0_CLK_STAT		= 0x0c,
	SDIO1_CLK_STAT		= 0x0d,
	I2S_CLK_STAT		= 0x0e,
	I2C0_CLK_STAT		= 0x0f,
	I2C1_CLK_STAT		= 0x10,
	I2C2_CLK_STAT		= 0x11,
	UART0_CLK_STAT		= 0x12,
	UART1_CLK_STAT		= 0x13,
	UART2_CLK_STAT		= 0x14,
	UART3_CLK_STAT		= 0x15,
	I3C_CLK_STAT		= 0x16,
	USIM0_CLK_STAT		= 0x17,
	USIM1_CLK_STAT		= 0x18,
	TIMER_WDT_CLK_STAT	= 0x19,
	TIMER_PWM_CLK_STAT	= 0x20,

	MAX_CLK_STAT		= 0x21,
	
} clk_stat_name;

/*this only use for device from dbg_clk to usb */


typedef enum
{
	DBG_MCLK_200M 		= 0x1,		/*200M clk*/
	DBG_MCLK_250M 		= 0x2,		/*250M clk*/
	DBG_MCLK_300M 		= 0x4,		/*300M clk*/
	DBG_MCLK_375M 		= 0x8,		/*375M clk*/
	DBG_MCLK_MAX	
}dbg_mclk_cfg;


typedef enum
{
	DBG_CLK_32K			= 0x1,		/*32K clk*/
	DBG_CLK_26M			= 0x2,		/*26M clk*/
	DBG_HALF_MCLK		= 0x4,		/*half dbg mclk sel*/
	DBG_MCLK			= 0x8,  	/*dbg mclk sel*/
}dbg_wclk_cfg;


typedef enum
{
	CP_CLK_32K			= 0x1,		/*32K clk*/
	CP_CLK_26M			= 0x2,		/*26M clk*/
	CP_HALF_MCLK		= 0x4,		/*half cp mclk sel*/
	CP_MCLK				= 0x8,  	/*half cp mclk sel*/
}cp_wclk_cfg;

typedef enum
{
	AP_MCLK_500M 		= 0x1,		/*500M clk*/
	AP_MCLK_600M 		= 0x2,		/*600M clk*/
	AP_MCLK_750M		= 0x4,		/*750M clk*/
	AP_MCLK_1000M		= 0x8,		/*1000M clk*/
}ap_mclk_cfg;

typedef enum
{
	AP_CLK_32K			= 0x1,		/*32K clk*/
	AP_CLK_26M			= 0x2,		/*26M clk*/
	AP_HALF_MCLK		= 0x4,		/*half AP mclk sel*/
	AP_MCLK				= 0x8,  	/*half AP mclk sel*/
}ap_wclk_cfg;

typedef enum
{
	HB_MCLK_200M 		= 0x1,		/*200M clk*/
	HB_MCLK_300M 		= 0x2,		/*300M clk*/
	HB_MCLK_375M		= 0x4,		/*375M clk*/

}hb_mclk_cfg;

typedef enum
{
	HB_CLK_32K			= 0x1,		/*32K clk*/
	HB_CLK_26M			= 0x2,		/*26M clk*/
	HB_HALF_MCLK		= 0x4,		/*50M clk*/
	HB_MCLK				= 0x8,  	/*100M clk*/
}hb_wclk_cfg;

#if 0
typedef enum
{
	LP4_MCLK_200M 		= 0x1,		/*200M clk*/
	LP4_MCLK_200M 		= 0x2,		/*200M clk*/
	LP4_MCLK_200M		= 0x4,		/*200M clk*/
	LP4_MCLK_200M		= 0x8,		/*200M clk*/
}lp4_mclk_cfg;

typedef enum
{
	LP4_CLK_32K			= 0x1,		/*32K clk*/
	LP4_CLK_26M			= 0x2,		/*26M clk*/
	LP4_HALF_MCLK		= 0x4,		/*50M clk*/
	LP4_MCLK				= 0x8,  	/*100M clk*/
}lp4_wclk_cfg;
#endif
typedef enum
{
	TOP_MCLK_200M 		= 0x1,		/*200M clk*/
	TOP_MCLK_250M 		= 0x2,		/*250M clk*/
	TOP_MCLK_300M 		= 0x4,		/*300M clk*/
	TOP_MCLK_375M 		= 0x8,		/*375M clk*/
	TOP_MCLK_MAX	
}soc_top_mclk_cfg;

typedef enum
{
	TOP_CLK_32K			= 0x1,		/*32K clk*/
	TOP_CLK_26M			= 0x2,		/*26M clk*/
	TOP_HALF_MCLK		= 0x4,		/*half mclk*/
	TOP_MCLK			= 0x8,  	/*mclk clk*/
}soc_top_wclk_cfg;
	


typedef enum
{
	QSPI_CLK_32K			= 0x1,		/*32K clk*/
	QSPI_CLK_26M			= 0x2,		/*26M clk*/
	QSPI_HALF_MCLK			= 0x4,		/* half qspi mclk sel*/
	QSPI_MCLK				= 0x8,		/* qspi mclk sel*/
}qspi_wclk_cfg;

#if 0
typedef enum
{
	USB_MCLK_200M 		= 0x1,		/*200M clk*/
	USB_MCLK_200M 		= 0x2,		/*200M clk*/
	USB_MCLK_200M		= 0x4,		/*200M clk*/
	USB_MCLK_200M		= 0x8,		/*200M clk*/
}usb_mclk_cfg;

typedef enum
{
	USB_CLK_32K			= 0x1,		/*32K clk*/
	USB_CLK_26M			= 0x2,		/*26M clk*/
	USB_HALF_MCLK		= 0x4,		/*50M clk*/
	USB_MCLK				= 0x8,  	/*100M clk*/
}usb_wclk_cfg;
#endif



typedef enum
{
	SDIO_CLK_32K			= 0x1,		/*32K clk*/
	SDIO_CLK_25M			= 0x8,		/*26M clk*/
	SDIO_HALF_MCLK			= 0x4,		/*100M clk*/
	SDIO_MCLK				= 0x8,  	/*200M clk*/
}sdio_wclk_cfg;

typedef enum
{
	I2S_MCLK_100M 		= 0x1,		/*100M clk*/
	I2S_MCLK_MAX	
}i2s_mclk_cfg;

typedef enum
{
	I2S_CLK_32K			= 0x1,		/*32K clk*/
	I2S_CLK_26M			= 0x2,		/*26M clk*/
	I2S_HALF_MCLK		= 0x4,		/*50M clk*/
	I2S_MCLK			= 0x8,  	/*100M clk*/
}i2s_wclk_cfg;


typedef enum
{
	I2C_CLK_32K			= 0x1,		/*32K clk*/
	I2C_CLK_26M			= 0x2,		/*26M clk*/
	I2C_CLK_50M			= 0x4,		/*50M clk*/
	I2C_CLK_100M		= 0x8,  	/*100M clk*/
}i2c_wclk_cfg;

typedef enum
{
	UART_CLK_32K		= 0x1,		/*32K clk*/
	UART_CLK_26M		= 0x2,		/*26M clk*/
	UART_CLK_50M		= 0x4,		/*50M clk*/
	UART_CLK_100M		= 0x8,  	/*100M clk*/
}uart_wclk_cfg;

typedef enum
{
	I3C_MCLK_100M 		= 0x0,		/*500M clk*/

}i3c_mclk_cfg;

typedef enum
{
	I3C_CLK_32K			= 0x1,		/*32K clk*/
	I3C_CLK_26M			= 0x2,		/*26M clk*/
	I3C_CLK_50M			= 0x4,		/*50M clk*/
	I3C_CLK_100M		= 0x8,  	/*100M clk*/
}i3c_wclk_cfg;
	
typedef enum
{
	USIM_CLK_32K 		= 0x1,		/*32K clk*/
	USIM_CLK_26M 		= 0x2,		/*26M clk*/
	USIM_CLK_50M		= 0x4,		/*50M clk*/
	USIM_CLK_100M		= 0x8,		/*100M clk*/
}usim_wclk_cfg;

typedef enum
{
	TIMER_CLK_32K 		= 0x1,		/*32K clk*/
	TIMER_CLK_26M 		= 0x2,		/*26M clk*/
	TIMER_CLK_50M		= 0x4,		/*50M clk*/
	TIMER_CLK_100M		= 0x8,		/*100M clk*/
}timer_wclk_cfg;



typedef union
{
  struct
  {
    uint32_t clk_on:1;              	 /*!< bit:  0 clk on ctl */
    uint32_t clk_gate:1;                 /*!< bit:  1 wclk clk gate */
    uint32_t clk_ctrl:1;                 /*!< bit:  2  Clock divided and switch process control */
    uint32_t pll_sel:2;                  /*!< bit:  3-4  PLL selection */
    uint32_t vol_chg:1;                  /*!< bit:  5  voltage change indication */
	uint32_t reserved:4;				 /*!< bit:  6-9  reserve */
	uint32_t wclk_div_up:1;               /*!< bit: 10  wclk_div_update */
	uint32_t wclk_mux_up:1;               /*!< bit: 11  wclk_mux_update */
	uint32_t wclk_div:10;                  /*!< bit: 12-21  wclk_div  */
	uint32_t reserve:2;				 	/*!< bit:  22-23  reserve */
	uint32_t wclk_sel:4;                  /*!< bit:  24-27  wclk_sel */
	uint32_t reserv:4;					/*!< bit:  28-31  reserve */
	
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
} DEV_CLK_CTRL_Type;

typedef union
{
  struct
  {
    uint32_t clk_on:1;              	 /*!< bit:  0 clk on ctl */
    uint32_t clk_gate:1;                 /*!< bit:  1 wclk clk gate */
    uint32_t clk_ctrl:1;                 /*!< bit:  2  Clock divided and switch process control 0: Under HW control 1: Under SW control*/
    uint32_t pll_sel:2;                  /*!< bit:  3-4  PLL selection */
    uint32_t vol_chg:1;                  /*!< bit:  5  voltage change indication */
	uint32_t reserved:11;				 /*!< bit:  6-16  reserve */
	uint32_t wclk_div_up:1;               /*!< bit: 17  wclk_div_update */
	uint32_t wclk_mux_up:1;               /*!< bit:  18  wclk_mux_update */
	uint32_t mclk_mux_up:1;               /*!< bit:  19  mclk_mux_update */
	uint32_t wclk_div:4;                  /*!< bit:  20-23  wclk_div  */
	uint32_t wclk_sel:4;                  /*!< bit:  24-27  wclk_sel */
	uint32_t mclk_sel:4;                  /*!< bit:  28-31  wclk_sel */
	
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
}CLK_CTRL_Type;


typedef union
{
  struct
  {

	uint32_t cgu_idle:1;               /*!< bit: 0 CGU status:0: CGU in wrking 1: CGU in idle */
	uint32_t clk_gated:1;               /*!< bit:  1  Working Clock gating status 0:running 1:gate off */
	uint32_t hw_gate_request:1;         /*!< bit:  2  Clock gating request from HW 0:no request 1:request */
	uint32_t wclk_div_done:1;           /*!< bit:  3  Working clock divide done 0:no update 1:update  */
	uint32_t wclk_sel_done:1;           /*!< bit:  4  Working clock select done 0:no update 1:update  */
	uint32_t mclk_sel_done:1;            /*!< bit: 5  main clock select done 0:no update 1:update  */	
	uint32_t clk_rdy:1;			 		/*!< bit: 6  IP clock switch status 0:no ready 1:ready  */
	uint32_t reserved:25;				 /*!< bit:  7-31  reserve */
				
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
} CLK_STAT_Type;


int dw_clk_set(clk_name clk_dev,uint32_t mclk, uint32_t wclk,uint32_t clk_div);


#else

#define  DW_CLK_CTRL_BASE      0x60104160
#define  DW_CLK_STAT_BASE      0x60104164

#define xDEV_WCLK_SEL_Pos      0U 
#define xDEV_WCLK_DIV_Pos      4U 


#define  DW_CLK_PER2_EN_BASE      0x6200900c
#define  DW_CLK_GLB_EN_BASE       0x6011c000

#define  DW_CLK_PER1_EN_BASE      0x630c0024
#define  DW_CLK_PER1_EN_CFG1      0x630C0028
#define  DW_CLK_CPSS_EN_BASE      0x81000308


typedef enum
{

	
	SDIO0_CLK_CTRL		= 0x00,
	SDIO1_CLK_CTRL		= 0x01,
	I2S_CLK_CTRL		= 0x02,
	I2C0_CLK_CTRL		= 0x03,
	I2C1_CLK_CTRL		= 0x04,
	I2C2_CLK_CTRL		= 0x05,
	UART0_CLK_CTRL		= 0x06,
	UART1_CLK_CTRL		= 0x07,
	UART2_CLK_CTRL		= 0x08,
	UART3_CLK_CTRL		= 0x09,
	I3C_CLK_CTRL		= 0x0A,
	USIM0_CLK_CTRL		= 0x0B,
	USIM1_CLK_CTRL		= 0x0C,
	TIMER_WDT0_CLK_CTRL	= 0x0D,
	TIMER_PWM_CLK_CTRL	= 0x0E,
	IO_CLK_CTRL			= 0x0F,
	MMU_CLK_CTRL		= 0x10,
	DDR_SW_CLK_CTRL		= 0x11,
	CPU2DDR_CLK_CTRL	= 0x12,
	M3_CORE_CLK_CTRL	= 0x13,
	PER12DDR_CLK_CTRL	= 0x14,
	PER22DDR_CLK_CTRL	= 0x15,
	SOC_NIC_CLK_CTRL	= 0x16,
	SOC_TOP_CLK_CTRL	= SOC_NIC_CLK_CTRL,
	AP_CLK_CTRL			= 0x17,
	DBG_CLK_CTRL		= 0x18,
	QSPI_FLASH_CLK_CTRL	= 0x19,
	ETH_TX_CLK_CTRL		= 0x1A,
	PER1_MTX_CLK_CTRL	= 0x1B,
	CPU_DMA_CLK_CTRL	= 0x1C,
	SOC_USB_CLK_CTRL	= 0x1D,
	WDT_M3_CLK_CTRL		= 0x1E,
	EFUSE_CLK_CTRL		= 0x1F,	
	PER2DMA_CLK_CTRL    = 0x20,	
	MMUKER_CLK_CTRL     = 0x21,	
	ADCTS_CLK_CTRL      = 0x22,	
	RSVX23_CLK_CTRL        = 0x23,	
	UL_CLK_CTRL			= 0x24,
	MDM_UL_CLK          = UL_CLK_CTRL,
	DL_CLK_CTRL			,
	MDM_DL_CLK          = DL_CLK_CTRL,
	RFD_BB_CLK_CTRL		,
	MDM_RFD_CLK         = RFD_BB_CLK_CTRL,
	ADC_BB_CLK_CTRL		,
	DAC_BB_CLK_CTRL		,
	RFFE_BB_CLK_CTRL	,
	MDM_RFFE_CLK        = RFFE_BB_CLK_CTRL,
	CREF_26M_CLK         =0x2A,
	CP_CLK_CTRL			=0x2B,
	STTC_CLK_CTRL		,
	MDM_STTC_CLK        = STTC_CLK_CTRL,  
	SEC_CLK_CTRL		,
	MDM_L2SEC_CLK       = SEC_CLK_CTRL,
	PDADC_BB_CLK_CTRL	, //0x2E
	RSVX2F_CLK_CTRL     ,
	RSVX30_CLK_CTRL     ,
	RSVX31_CLK_CTRL     ,	
	RSVX32_CLK_CTRL     ,		
	RSVX33_CLK_CTRL     ,
	RSVX34_CLK_CTRL     ,	
	PER2_MTX_CLK_CTRL	=0x35,
	QSPI_SHARE_CLK_CTRL	,
	DDR_BYP_CLK_CTRL	,
	DFE_CLK_CTRL		,
	MDM_DFE_CLK         = DFE_CLK_CTRL,
	MDM2DDR_CLK_CTRL	,
	HBUS_AXIM_CLK_CTRL	,
	HB_CLK_CTRL			= HBUS_AXIM_CLK_CTRL,
	HBUS_MEM_CLK_CTRL	,
	PTP_REF_CLK_CTRL	,
	RSVX3D_CLK_CTRL     ,		
	PSENSOR_CLK_CTRL	=0x3E,
	SDIO0_TX_CLK_CTRL	,
	SDIO0_TM_CLK_CTRL	,
	SDIO1_TX_CLK_CTRL	,
	SDIO1_TM_CLK_CTRL	,
	RSVX43_CLK_CTRL     ,	

	SOC_USB_UTMI_CLK_CTRL=0x44,
	RSVX45_CLK_CTRL     ,		
	CP2DDRCTRL_CLK_CTRL =0x46,
	TIMER_PWM1_CLK_CTRL,
	TIMER_PWM2_CLK_CTRL,
	TIMER_PWM3_CLK_CTRL,
	TIMER_PWM4_CLK_CTRL,
	TIMER_PWM5_CLK_CTRL,
	TIMER_WDT1_CLK_CTRL,
	TIMER_WDT2_CLK_CTRL,
	TIMER_WDT3_CLK_CTRL,
	TIMER_AP_CLK_CTRL,
	MAX_USED_CLK_NUM,
	MAX_CLK_CTRL		,
	
} clk_name;
	

typedef enum
{
	SDIO0_CLK_STAT		= 0x00,
	SDIO1_CLK_STATL		= 0x01,
	I2S_CLK_STAT		= 0x02,
	I2C0_CLK_STAT		= 0x03,
	I2C1_CLK_STAT		= 0x04,
	I2C2_CLK_STAT		= 0x05,
	UART0_CLK_STAT		= 0x06,
	UART1_CLK_STAT		= 0x07,
	UART2_CLK_STAT		= 0x08,
	UART3_CLK_STAT		= 0x09,
	I3C_CLK_STAT		= 0x0A,
	USIM0_CLK_STAT		= 0x0B,
	USIM1_CLK_STAT		= 0x0C,
	TIMER_WDT0_CLK_STAT	= 0x0D,
	TIMER_PWM_CLK_STAT	= 0x0E,
	IO_CLK_STAT			,
	MMU_CLK_STAT		,
	DDR_SW_CLK_STAT		,
	CPU2DDR_CLK_STAT	,
	M3_CORE_CLK_STAT	,
	PER12DDR_CLK_STAT	,
	PER22DDR_CLK_STAT	,
	SOC_NIC_CLK_STAT	,
	CPU_CORE_CLK_STAT	,
	DBG_ATB_CLK_STAT	,
	PER1_QSPI_CLK_STAT	,
	ETH_TX_CLK_STAT		,
	PER1_MTX_CLK_STAT	,
	CPU_DMA_CLK_STAT	,
	SOC_USB_CLK_STAT	,
	WDT_M3_CLK_STAT		,
	UI_CLK_STAT			= 0x24,
	DL_CLK_STAT			,
	RFD_BB_CLK_STAT		,
	ADC_BB_CLK_STAT		,
	DAC_BB_CLK_STAT		,
	RFFE_BB_CLK_STAT	,
	CP_CORE_CLK_STAT	=0x2B,
	STTC_CLK_STAT		,
	SEC_CLK_STAT		,
	PER2_MTX_CLK_STAT	=0x35,
	QSPI_SHARE_CLK_STAT	,
	DDR_BYP_CLK_STAT	,
	DFE_CLK_STAT		,
	MDM2DDR_CLK_STAT	,
	HBUS_AXIM_CLK_STAT	,
	HBUS_MEM_CLK_STAT	,
	PTP_REF_CLK_STAT	,
	PSENSOR_CLK_STAT	=0x3E,
	SDIO0_TX_CLK_STAT	,
	SDIO0_TM_CLK_STAT	,
	SDIO1_TX_CLK_STAT	,
	SDIO1_TM_CLK_STAT	,
	PER2SS_TEST_CLK_STAT,
	SOC_USB_UTMI_CLK_STAT=0x44,
	CP2DDRCTRL_CLK_STAT	=0x46,
	TIMER_PWM1_CLK_STAT	,
	TIMER_PWM2_CLK_STAT	,
	TIMER_PWM3_CLK_STAT	,
	TIMER_PWM4_CLK_STAT	,
	TIMER_PWM5_CLK_STAT	,
	TIMER_WDT1_CLK_STAT	,
	TIMER_WDT2_CLK_STAT	,
	TIMER_WDT3_CLK_STAT	,
	TIMER_AP_CLK_STAT	,


	MAX_CLK_STAT ,
	
} clk_stat_name;

typedef enum
{

	SDIO_SLAVE_EN		= 0x00,
	DMAC8_EN			= 0x01,
	PKA_EN				= 0x02,
	QSPI_SHARE_EN		= 0x03,
	SDIO0_EN			= 0x04,
	SDIO1_EN			= 0x05,
	SPACC_EN			= 0x06,
	I2C0_EN				= 0x07,
	I2C1_EN				= 0x08,
	I2C2_EN				= 0x09,
	I2S_EN				= 0x0A,
	I3C_EN				= 0x0B,
	IRIG_EN				= 0x0C,
	UART0_EN			= 0x0F,
	UART1_EN			= 0x10,
	UART2_EN			= 0x11,
	UART3_EN			= 0x12,
	TRNG_EN				= 0x13,
	SDIO0_BCLK_EN		= 0x14,
	SDIO1_BCLK_EN		= 0x15,
	SDIO0_TMCLK_EN		= 0x16,
	SDIO1_TMCLK_EN		= 0x17,
	PER2_NIC_EN			= 0x19,
	SOC_NIC_EN 			= 0x1A,
	DDR_SW_EN 			= 0x1B,

	GPIO_EN				= 0x20,
	USB_EN				= 0x21,
	EFS_EN				= 0x22,
	TS_EN				= 0x25,
	HBUS_EN				= 0x26,
	IOMUX_EN			= 0x27,
	PWM_TIMER_EN		= 0x28,
	PWM_TIMER0_EN		= 0x29,
	PWM_TIMER1_EN		= 0x2A,
	PWM_TIMER2_EN		= 0x2B,
	PWM_TIMER3_EN		= 0x2C,
	PWM_TIMER4_EN		= 0x2D,
	PWM_TIMER5_EN		= 0x2E,
	WDT_TIMER_EN		= 0x30,
	WDT_TIMER0_EN		= 0x31,
	WDT_TIMER1_EN		= 0x32,
	WDT_TIMER2_EN		= 0x33,
	WDT_TIMER3_EN		= 0x34,
	ADC_VOLT_EN			= 0x35,
	ADC_TEMP_EN			= 0x36,
	PSENSOR1_EN			= 0x37,
	PSENSOR2_EN			= 0x38,
	WDG_M3_EN			= 0x39,
	DBG_EN				= 0x3A,
	USB_PMU_EN			= 0x3B,
	GPIO_32K_FORCE_EN	= 0x3C,
	
	ETH_TX_EN			= 0x40,
	QSPI_FLASH_EN		= 0x41,
	
	USIM1_EN            = 0x50,
	USIM0_EN            = 0x51,

	MAX_CLK_EN		= 0xff,
	
} clk_en_name;

typedef union
{
  struct
  {
    uint32_t wclk_sel:3;              	 /*!< bit:  0-2 wclk_sel */
    uint32_t reserved:1;                 /*!< bit:  3 reserved */
    uint32_t wclk_div:4;                 /*!< bit:  4-7  wclk_div*/
    uint32_t reserved2:24;                  /*!< bit:  8-31  reserved */

	
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
}CLK_CTRL_Type;


typedef union
{
  struct
  {

	uint32_t curr_state:3;               /*!< bit: 0-2 clk swtiching FSM current statue */
	uint32_t reserved:5;               	/*!< bit:  3-7  reserved */
	uint32_t sel_src:8;         		/*!< bit:  8-15  clk swtiching sel source  */
	uint32_t en_Src:8;           		/*!< bit:  16-23  indicate the clki should not be gated outside */
	uint32_t curr_div:4;           		/*!< bit:  24-27  clock dividor，fdiv=fmax/(div+1)  */

	uint32_t reserved1:4;				/*!< bit:  28-31  reserve */
				
  } b;                                   /*!< Structure used for bit  access */
  uint32_t w;                            /*!< Type      used for word access */
} CLK_STAT_Type;


	
typedef enum
{
	SDIO_CLK_25M			= 0x0,		/*26M clk*/
	SDIO_CLK_150M			= 0x1,		/* 150M clk*/
	SDIO_CLK_187M			= 0x2,		/* 187.5M clk*/
	SDIO_CLK_200M			= 0x3,		/* 200M clk*/
	SDIO_CLK_400M			= 0x4,		/* 400M clk*/

}sdio_bclk_cfg;


typedef enum
{
	I2S_CLK_26M 		= 0x0,		/*26M clk*/
	I2S_CLK_61M 		= 0x1,		/*61.44M clk*/
	I2S_CLK_96M 		= 0x2,		/*96M clk*/
	I2S_CLK_97M 		= 0x3,		/*96.77M clk*/

}i2s_wclk_cfg;
	
typedef enum
{
	I2C_CLK_26M 	= 0x0,		/*26M clk*/
	I2C_CLK_60M 	= 0x1,		/*60M clk*/
	I2C_CLK_96M 	= 0x2,		/*96.77M clk*/
	I2C_CLK_100M	= 0x3,		/*100M clk*/
}i2c_wclk_cfg;

typedef enum
{
	UART_CLK_26M		= 0x0,		/*26M clk*/
	UART_CLK_60M		= 0x1,		/*60M clk*/
	UART_CLK_96M		= 0x2,		/*96.77M clk*/
	UART_CLK_100M		= 0x3,  	/*100M clk*/
}uart_wclk_cfg;

typedef enum
{
	I3C_CLK_26M			= 0x0,		/*26M clk*/
	I3C_CLK_125M		= 0x1,		/*125M clk*/
	I3C_CLK_150M		= 0x2,		/*150M clk*/
	I3C_CLK_187M		= 0x3,  	/*187.5M clk*/

}i3c_wclk_cfg;

typedef enum
{
	USIM_CLK_26M 		= 0x0,		/*32K clk*/
	USIM_CLK_46M 		= 0x1,		/*46.875M clk*/
	USIM_CLK_60M		= 0x2,		/*60M clk*/

}usim_wclk_cfg;
	
typedef enum
{
	TIMER_CLK_32K		= 0x0,		/*32K clk*/
	TIMER_CLK_26M		= 0x1,		/*26M clk*/
	TIMER_CLK_100M		= 0x2,		/*100M clk*/
}timer_wclk_cfg;

typedef enum
{
	IO_CLK_26M			= 0x0,		/*26M clk*/
	IO_CLK_50M			= 0x1,		/*50M clk*/

}io_wclk_cfg;

typedef enum
{
	MMU_CLK_26M			= 0x0,		/*26M clk*/
	MMU_CLK_200M		= 0x1,		/*200M clk*/
	MMU_CLK_250M		= 0x2,		/*250M clk*/
	MMU_CLK_300M		= 0x3,		/*300M clk*/
	MMU_CLK_375M		= 0x4,		/*375M clk*/

}mmu_wclk_cfg;

typedef enum
{
	DDR_SW_CLK_26M		= 0x0,		/*26M clk*/
	DDR_SW_CLK_200M		= 0x1,		/*200M clk*/
	DDR_SW_CLK_300M		= 0x2,		/*300M clk*/
	DDR_SW_CLK_375M		= 0x3,		/*375M clk*/

}ddr_sw_wclk_cfg;

typedef enum
{
	CPU2DDR_CLK_26M		= 0x0,		/*26M clk*/
	CPU2DDR_CLK_153M	= 0x1,		/*153.6M clk*/
	CPU2DDR_CLK_200M	= 0x2,		/*300M clk*/
	CPU2DDR_CLK_375M	= 0x3,		/*375M clk*/
	CPU2DDR_CLK_500M	= 0x4,		/*500M clk*/

}cpu2ddr_wclk_cfg;

typedef enum
{
	CM3_CORE_CLK_26M	= 0x0,		/*26M clk*/
	CM3_CORE_CLK_153M	= 0x1,		/*153.6M clk*/
	CM3_CORE_CLK_250M	= 0x2,		/*250M clk*/
	CM3_CORE_CLK_300M	= 0x3,		/*300M clk*/
	CM3_CORE_CLK_375M	= 0x4,		/*375M clk*/

}cm3_core_wclk_cfg;

/* this type can use per12ddr_clk_ctrl and per22ddr_clk_ctrl*/
typedef enum
{
	PER2DDR_CLK_26M		= 0x0,		/*26M clk*/
	PER2DDR_CLK_150M	= 0x1,		/*150M clk*/
	PER2DDR_CLK_153M	= 0x2,		/*153.6M clk*/
	PER2DDR_CLK_187M	= 0x3,		/*187M clk*/
	PER2DDR_CLK_200M	= 0x4,		/*200M clk*/

}per2ddr_wclk_cfg;
	
typedef enum
{
	SOC_NIC_CLK_26M		= 0x0,		/*26M clk*/
	SOC_NIC_CLK_150M	= 0x1,		/*150M clk*/
	SOC_NIC_CLK_153M	= 0x2,		/*153.6M clk*/
	SOC_NIC_CLK_187M	= 0x3,		/*187M clk*/
	SOC_NIC_CLK_200M	= 0x4,		/*200M clk*/

}soc_nic_wclk_cfg;

typedef enum
{
	AP_CORE_CLK_26M		= 0x0,		/*26M clk*/
	AP_CORE_CLK_500M	= 0x1,		/*500M clk*/
	AP_CORE_CLK_600M	= 0x2,		/*600M clk*/
	AP_CORE_CLK_750M	= 0x3,		/*750M clk*/
	AP_CORE_CLK_1000M	= 0x4,		/*1000M clk*/

}ap_core_wclk_cfg;

typedef enum
{
	DBG_ATB_CLK_26M		= 0x0,		/*26M clk*/
	DBG_ATB_CLK_153M	= 0x1,		/*153.6M clk*/
	DBG_ATB_CLK_200M	= 0x2,		/*200M clk*/
	DBG_ATB_CLK_300M	= 0x3,		/*300M clk*/
	DBG_ATB_CLK_375M	= 0x4,		/*375M clk*/

}dbg_atb_wclk_cfg;

typedef enum
{
	QSPI_CLK_26M			= 0x0,		/*26M clk*/
	QSPI_CLK_200M			= 0x1,		/* 200M clk*/
	QSPI_CLK_250M			= 0x2,		/* 250M clk*/
	QSPI_CLK_333M			= 0x3,		/* 333.33M clk*/

}qspi_wclk_cfg;

typedef enum
{
	ETH_TX_CLK_26M			= 0x0,		/*26M clk*/
	ETH_TX_CLK_250M			= 0x1,		/* 250M clk*/

}eth_tx_wclk_cfg;
/* this type can use per1_mtx_clk_ctrl and per2_mtx_clk_ctrl as per1_nic and per2_nic*/

typedef enum
{
	PER_MTX_CLK_26M		= 0x0,		/*26M clk*/
	PER_MTX_CLK_100M	= 0x1,		/* 100M clk*/
	PER_MTX_CLK_150M	= 0x2,		/* 150M clk*/
	PER_MTX_CLK_187M	= 0x3,		/* 187.5M clk*/
	PER_MTX_CLK_200M	= 0x4,		/* 200M clk*/

}per_mtx_wclk_cfg;

/* this type can use cpu_dma_clk_ctrl and per2_dma_clk_ctrl*/
typedef enum
{
	DMA_CLK_26M		= 0x0,		/*26M clk*/
	DMA_CLK_250M	= 0x1,		/* 250M clk*/
	DMA_CLK_300M	= 0x2,		/* 300M clk*/
	DMA_CLK_375M	= 0x3,		/* 375M clk*/

}dma_wclk_cfg;

typedef enum
{
	SOC_USB_CLK_20M		= 0x0,		/*20M clk*/
	SOC_USB_CLK_50M		= 0x1,		/* 50M clk*/

}soc_usb_wclk_cfg;

typedef enum
{
	WDT_M3_CLK_32K	= 0x0,		/*32K clk*/
	WDT_M3_CLK_26M	= 0x1,		/* 26M clk*/
	WDT_M3_CLK_100M	= 0x2,		/* 100M clk*/

}wdt_m3_wclk_cfg;

	
typedef enum
{
	CP_CLK_26M			= 0x0,		/*26M clk*/
	CP_CLK_307M			= 0x1,		/*307.2M clk*/
	CP_CLK_500M			= 0x2,		/*500M clk sel*/
	CP_CLK_512M			= 0x3,  	/*512M clk sel*/
	CP_CLK_600M			= 0x4,  	/*600M clk sel*/
	CP_CLK_750M			= 0x5,  	/*750M clk sel*/

}cp_wclk_cfg;

typedef enum
{
	DDR_BYPASS_CLK_26M		= 0x0,		/*26M clk*/
	DDR_BYPASS_CLK_250M		= 0x1,		/* 250M clk*/
	DDR_BYPASS_CLK_500M		= 0x2,		/* 500M clk*/
	DDR_BYPASS_CLK_750M		= 0x3,		/* 750M clk*/

}ddr_bypass_wclk_cfg;

/* this type can use mdm2ddr_clk_ctrl and cp2ddr_clk_ctrl*/

typedef enum
{
	MDM2DDR_CLK_26M		= 0x0,		/*26M clk*/
	MDM2DDR_CLK_200M	= 0x1,		/* 200M clk*/
	MDM2DDR_CLK_300M	= 0x2,		/* 300M clk*/
	MDM2DDR_CLK_375M	= 0x3,		/* 375M clk*/

}mdm2ddr_wclk_cfg;


typedef enum
{
	HB_AXIM_CLK_26M     = 0x0,
	HB_AXIM_CLK_100M    = 0x1,
	HB_AXIM_CLK_300M    = 0x2,
	HB_AXIM_CLK_375M	= 0x3,		/*375M clk  for AXI Mem Trans*/

}hbaxim_wclk_cfg;



typedef enum
{
	HBMEM_CLK_26M	= 0x0,		/*26M mem clk*/
	HBMEM_CLK_300M	= 0x1,		/*300M mem clk*/
	HBMEM_CLK_384M	= 0x2,		/*384M mem clk*/
	HBMEM_CLK_428M	= 0x3,		/*428.57M clk for mem*/
	HBMEM_CLK_500M	= 0x4,		/*500M clk for mem*/
	HBMEM_CLK_600M  = 0x5
}hbmem_wclk_cfg;

typedef enum
{
	ETH_PTPREF_CLK_26M	= 0x0,		/*26M mem clk*/
	ETH_PTPREF_CLK_200M	= 0x1,		/*200M mem clk*/

}eth_ptpref_wclk_cfg;

typedef enum
{
	PSENSOR_CLK_6M	= 0x0,		/*6M mem clk*/

}psensor_wclk_cfg;
	
typedef enum
{
	SDIO_TX_CLK_26M		= 0x0,		/*26M mem clk*/
	SDIO_TX_CLK_6M 		= 0x1,		/*6M mem clk*/
	SDIO_TX_CLK_150M	= 0x2,		/*150M mem clk*/
	SDIO_TX_CLK_187M	= 0x3,		/*187.5M mem clk*/
	SDIO_TX_CLK_200M	= 0x4,		/*200M clk for mem*/

}sdio_tx_wclk_cfg;

typedef enum
{
	SDIO_TM_CLK_20M		= 0x0,		/*20M mem clk*/
	SDIO_TM_CLK_26M 	= 0x1,		/*26M mem clk*/
	SDIO_TM_CLK_60M 	= 0x1,		/*60M mem clk*/
}sdio_tm_wclk_cfg;
	
typedef enum
{
	USB_UTMI_CLK_60M	= 0x0,		/*60M mem clk*/

}soc_usb_utmi_wclk_cfg;	
	
typedef enum
{
	AP_TIMER_CLK_32K	= 0x0,		/*32K clk*/
	AP_TIMER_CLK_26M	= 0x1,		/* 26M clk*/

}ap_timer_wclk_cfg;


typedef enum
{
	MDM_DFE_CLK_26M  = 0x0,
	MDM_DFE_CLK_192M  = 0x1,	
	MDM_DFE_CLK_200M  = 0x2,	
	MDM_DFE_CLK_250M  = 0x3,
	MDM_DFE_CLK_256M  = 0x4,   //default, fpga fix			
}mdm_dfe_wclk_cfg;

typedef enum
{
	MDM_UL_CLK_26M  = 0x0,
	MDM_UL_CLK_375M  = 0x1,	
	MDM_UL_CLK_384M  = 0x2,	
	MDM_UL_CLK_500M  = 0x3,
	MDM_UL_CLK_512M  = 0x4,   //default, fpga fix			
}mdm_ul_wclk_cfg;

typedef enum
{
	MDM_DL_CLK_26M  = 0x0,
	MDM_DL_CLK_375M  = 0x1,	
	MDM_DL_CLK_384M  = 0x2,	
	MDM_DL_CLK_500M  = 0x3,
	MDM_DL_CLK_512M  = 0x4,   //default, fpga fix			
}mdm_dl_wclk_cfg;

typedef enum
{
	MDM_STTC_CLK_26M  = 0x0,
	MDM_STTC_CLK_192M  = 0x1,	
	MDM_STTC_CLK_200M  = 0x2,	
	MDM_STTC_CLK_250M  = 0x3,
	MDM_STTC_CLK_256M  = 0x4,   //default, fpga fix			
}mdm_sttc_wclk_cfg;


typedef enum
{
	MDM_SEC_CLK_26M   = 0x0,
	MDM_SEC_CLK_200M  = 0x1,	
	MDM_SEC_CLK_250M  = 0x2,	
	MDM_SEC_CLK_300M  = 0x3,
	MDM_SEC_CLK_375M  = 0x4,   //default, fpga fix			
}mdm_sec_wclk_cfg;

typedef enum
{
	MDM_RFD_CLK_26M   = 0x0,
	MDM_RFD_CLK_192M  = 0x1,	
	MDM_RFD_CLK_200M  = 0x2,	
	MDM_RFD_CLK_250M  = 0x3,
	MDM_RFD_CLK_256M  = 0x4,   //default, fpga fix			
}mdm_rfd_wclk_cfg;


typedef enum
{
	MDM_ADC_CLK_26M   = 0x0,
	MDM_ADC_CLK_192M  = 0x1,	
	MDM_ADC_CLK_200M  = 0x2,	
	MDM_ADC_CLK_250M  = 0x3,
	MDM_ADC_CLK_256M  = 0x4,   //default, fpga fix			
}mdm_adc_wclk_cfg;

typedef enum
{
	MDM_DAC_CLK_26M   = 0x0,
	MDM_DAC_CLK_192M  = 0x1,	
	MDM_DAC_CLK_200M  = 0x2,	
	MDM_DAC_CLK_250M  = 0x3,
	MDM_DAC_CLK_256M  = 0x4,   //default, fpga fix			
}mdm_dac_wclk_cfg;

typedef enum
{
	MDM_PDADC_CLK_26M   = 0x0, 
	MDM_PDADC_CLK_50M   = 0x1,
	MDM_PDADC_CLK_64M   = 0x2,	
	MDM_PDADC_CLK_76M8  = 0x3,
	MDM_PDADC_CLK_100M  = 0x4,		  			
}mdm_pdadc_wclk_cfg;


typedef enum
{
	MDM_RFFE_CLK_26M   = 0x0,
	MDM_RFFE_CLK_60M  = 0x1,	
	MDM_RFFE_CLK_61M4  = 0x2,	
	MDM_RFFE_CLK_100M  = 0x3, 
	MDM_RFFE_CLK_153M6 = 0x4,   //default, fpga fix						
}mdm_rffe_wclk_cfg;


typedef enum
{
	REF_CLK_26M 	=0,
	REF_CLK_38_4M	=1,
	REF_CLK_52M		=2,
	REF_CLK_76_8M 	=3,


	REF_CLK_MAX		=4,
	
}ref_clk_type;

int dw_clk_set(clk_name clk_dev, uint32_t wclk, uint32_t clk_div);
uint32_t dw_cur_ref_clk_get();

#endif

#define  PLL_EN    (1<<0)
#define  PLL_DIS   (0<<0)

#define  PLL_DCO_EN    (1<<1)
#define  PLL_DCO_DIS   (0<<0)

#define PLL_FRAC_EN      (1)
#define PLL_FREQ_OFFSET_POS  (4)


#define  PLL_DIVN_MASK  (0x1ff)
#define  PLL_DIV_SYS_POS    (9)
#define  PLL_DIV_PRE_POS    (12)


#define  PLL_READY_CLOCK_MASK  (0x1)

typedef struct  dw_pll_regs
{
	volatile uint32_t  pll_dco_en; 
	volatile uint32_t  pll_bypass; //Input reference clock(FREF_CK ) bypass enable 
	                      //1�b1: output clock(PLL_CK)=FREF(26M) 1�b0: PLL_CK=DCO_CK(vco out)
	volatile uint32_t  foff_fracs4_fracen0; //[27:4], Fractional mode frequency offset;  [0], frac en
	volatile uint32_t  div_dpre12_divsys9_divn; //PLL output frequency 1500MHz ~ 3000MHz DIV_N= DCO_CK/FREF_PFD
	volatile uint32_t  ssc; //not care
	volatile uint32_t  pll_loop_ctrl; //keep the default value
	volatile uint32_t  pll_debug;   //debug_mode_en [0]	
	volatile uint32_t  pll_status; // LOCK_DET[3:1]  RDY_CLK[0]  

	//
}dw_pll_regs_t;

typedef struct  dw_pll_setting {
	uint32_t    clk;
	uint32_t    div_int_part;
	uint32_t    div_frac_part;
}dw_pll_setting_t;

uint32_t dw_clk_get(clk_name clk_dev);


int dw_pll_relock(dw_pll_regs_t *pll_regs, dw_pll_setting_t *pll_setting );


int dw_clk_update(clk_name clk_dev);

int dw_clk_on(clk_name clk_dev,bool on);
int dw_clk_gate(clk_name clk_dev,bool clk_gate_on);
int dw_clk_ctrl(clk_name clk_dev,bool clk_ctrl);
int dw_pll_sel(clk_name clk_dev,uint32_t pll_sel);
int dw_vol_chg(clk_name clk_dev,bool vol_chg);
CLK_STAT_Type dw_clk_stat_get(clk_stat_name clk_dev);
int dw_clk_cfg(clk_name clk_dev,bool on);

#endif
