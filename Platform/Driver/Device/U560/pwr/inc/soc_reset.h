/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : soc_reset.h
Description : System reset and boot mode control.
History:
***************************************************************************/

/***************************** Include Files *********************************/

#include "basic_io.h"
#include "stddef.h"



/************************** Constant Definitions *****************************/

/***************** Macros (Inline Functions) Definitions *********************/

/************************** Function Prototypes ******************************/
#define AON_BASE_ADDR 0x60100000

#define AON_RESET_SET AON_BASE_ADDR + 0x24

#define AON_RESET_MODE AON_BASE_ADDR + 0x344


typedef enum
{
	RESET_TO_NORMAL		=0,
	RESET_TO_PSM 		=1,
	RESET_TO_DL 		=6,


	RESET_MODE_MAX		=0xf,
	
}reset_type;


/******************************************************************************
*
* This function  is reset soc then start to dif mode
*
* @param	
*	reset_mode_set: 	reset mode 
*
* @return
*			
*
* @note		None
*
*******************************************************************************/

/* Returns the local handoff result. It does not wait for a reset ACK. */
int reset_mode_request(reset_type mode);
void reset_mode_set(reset_type mode);

reset_type start_mode_get(void);


