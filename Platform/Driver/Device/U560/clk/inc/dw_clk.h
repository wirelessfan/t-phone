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

#define CLK_DIFF_N		1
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
	CLK_OK	   			= 0x00,
	CLK_PARAM_ERROR    	= 0x01,

} clk_status;

typedef enum
{
	SDIO_MCLK_200M 		= 0x8,		/*200M clk*/
	SDIO_MCLK_MAX	    = 0x08,
}sdio_mclk_cfg;

typedef enum
{
	CLK_NO_DIV          = 0x0,
	CLK_DIV_2			= 0x2,		/*div 2*/
	CLK_DIV_3			= 0x3,		/*div 3*/
	CLK_DIV_4			= 0x4,		/*div 4*/
	CLK_DIV_6			= 0x6,  	/*div 6*/
}clk_div_cfg;

/* Clock control register index. The values are hardware IDs, gaps are clocks not used by this SDK. */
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
	TIMER_WDT0_CLK_CTRL	= 0x0D,
	TIMER_PWM_CLK_CTRL	= 0x0E,
	IO_CLK_CTRL			= 0x0F,
	AP_CLK_CTRL			= 0x17,
	QSPI_FLASH_CLK_CTRL	= 0x19,
	ETH_TX_CLK_CTRL		= 0x1A,
	CPU_DMA_CLK_CTRL	= 0x1C,
	SOC_USB_CLK_CTRL	= 0x1D,
	PER2DMA_CLK_CTRL    = 0x20,	
	QSPI_SHARE_CLK_CTRL	= 0x36,
	TIMER_PWM1_CLK_CTRL	= 0x47,
	TIMER_PWM2_CLK_CTRL	= 0x48,
	TIMER_PWM3_CLK_CTRL	= 0x49,
	TIMER_PWM4_CLK_CTRL	= 0x4A,
	TIMER_PWM5_CLK_CTRL	= 0x4B,
	TIMER_WDT1_CLK_CTRL	= 0x4C,
	TIMER_WDT2_CLK_CTRL	= 0x4D,
	TIMER_WDT3_CLK_CTRL	= 0x4E,
	TIMER_AP_CLK_CTRL	= 0x4F,

	MAX_CLK_CTRL		= 0x51,
} clk_name;


typedef enum
{
	SDIO0_CLK_STAT		= 0x00,
	SDIO1_CLK_STAT		= 0x01,
	I2S_CLK_STAT		= 0x02,
	I2C0_CLK_STAT		= 0x03,
	I2C1_CLK_STAT		= 0x04,
	I2C2_CLK_STAT		= 0x05,
	UART0_CLK_STAT		= 0x06,
	UART1_CLK_STAT		= 0x07,
	UART2_CLK_STAT		= 0x08,
	UART3_CLK_STAT		= 0x09,
	TIMER_WDT0_CLK_STAT	= 0x0D,
	TIMER_PWM_CLK_STAT	= 0x0E,
	IO_CLK_STAT			= 0x0F,
	PER1_QSPI_CLK_STAT	= 0x19,
	ETH_TX_CLK_STAT		= 0x1A,
	QSPI_SHARE_CLK_STAT	= 0x36,
	TIMER_PWM1_CLK_STAT	= 0x47,
	TIMER_PWM2_CLK_STAT	= 0x48,
	TIMER_PWM3_CLK_STAT	= 0x49,
	TIMER_PWM4_CLK_STAT	= 0x4A,
	TIMER_PWM5_CLK_STAT	= 0x4B,
	TIMER_WDT1_CLK_STAT	= 0x4C,
	TIMER_WDT2_CLK_STAT	= 0x4D,
	TIMER_WDT3_CLK_STAT	= 0x4E,
	TIMER_AP_CLK_STAT	= 0x4F,

	MAX_CLK_STAT ,
	
} clk_stat_name;

typedef enum
{
	SDIO_SLAVE_EN		= 0x00,
	QSPI_SHARE_EN		= 0x03,
	SDIO0_EN			= 0x04,
	SDIO1_EN			= 0x05,
	I2C0_EN				= 0x07,
	I2C1_EN				= 0x08,
	I2C2_EN				= 0x09,
	I2S_EN				= 0x0A,
	UART0_EN			= 0x0F,
	UART1_EN			= 0x10,
	UART2_EN			= 0x11,
	UART3_EN			= 0x12,
	SDIO0_BCLK_EN		= 0x14,
	SDIO1_BCLK_EN		= 0x15,
	SDIO0_TMCLK_EN		= 0x16,
	SDIO1_TMCLK_EN		= 0x17,
	GPIO_EN				= 0x20,
	USB_EN				= 0x21,
	EFS_EN				= 0x22,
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
	USB_PMU_EN			= 0x3B,
	ETH_TX_EN			= 0x40,
	QSPI_FLASH_EN		= 0x41,

	MAX_CLK_EN		= 0xff,
	
} clk_en_name;

typedef union
{
  struct
  {
    uint32_t wclk_sel:3;              	 /*!< bit:  0-2 wclk_sel */
    uint32_t reserved:1;                 /*!< bit:  3 reserved */
    uint32_t wclk_div:4;                 /*!< bit:  4-7  wclk_div*/
    uint32_t reserved2:24;               /*!< bit:  8-31  reserved */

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
	AP_CORE_CLK_26M		= 0x0,		/*26M clk*/
	AP_CORE_CLK_500M	= 0x1,		/*500M clk*/
	AP_CORE_CLK_600M	= 0x2,		/*600M clk*/
	AP_CORE_CLK_750M	= 0x3,		/*750M clk*/
	AP_CORE_CLK_1000M	= 0x4,		/*1000M clk*/

}ap_core_wclk_cfg;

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
	SDIO_TM_CLK_60M 	= 0x2,		/*60M mem clk*/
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
	REF_CLK_26M 	=0,
	REF_CLK_38_4M	=1,
	REF_CLK_52M		=2,
	REF_CLK_76_8M 	=3,

	REF_CLK_MAX		=4,
	
}ref_clk_type;

int dw_clk_set(clk_name clk_dev, uint32_t wclk, uint32_t clk_div);
uint32_t dw_clk_get(clk_name clk_dev);
int dw_clk_update(clk_name clk_dev);
int dw_clk_on(clk_name clk_dev,bool on);
int dw_clk_gate(clk_name clk_dev,bool clk_gate_on);
int dw_clk_ctrl(clk_name clk_dev,bool clk_ctrl);
CLK_STAT_Type dw_clk_stat_get(clk_stat_name clk_dev);
uint32_t dw_cur_ref_clk_get();
int dw_clk_cfg(clk_name clk_dev,bool on);

#endif
