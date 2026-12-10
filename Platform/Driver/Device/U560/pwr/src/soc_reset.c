/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : soc_reset.c
Description : System reset and boot mode control.
History:
***************************************************************************/

/***************************** Include Files *********************************/

#include "basic_io.h"
#include "stddef.h"
#include "soc_reset.h"

#if !defined(U560_RECOVERY_FULL_HYPERRAM) || (U560_RECOVERY_FULL_HYPERRAM != 1)
#include "poweroff_charge_internal.h"
#endif


/******************************************************************************
*
* This function  is to reset soc then start to different mode.
*
* @param
*	reset_mode_set: 	reset mode (RESET_TO_NORMAL / RESET_TO_DL)
* @return
*			void
*
* @note		None
*
*******************************************************************************/
int reset_mode_request(reset_type mode)
{
#if defined(U560_RECOVERY_FULL_HYPERRAM) && (U560_RECOVERY_FULL_HYPERRAM == 1)
    if (RESET_TO_DL == mode)
    {
        io_out32(0x60100494,2);
    }
    else if(RESET_TO_NORMAL == mode)
    {
        io_out32(0x60100494,5);

        usleep(10000);
    }

	io_out32(0x6010000c,0xBEEFBEEF);
	io_out32(0x60100404,0x10000);
	io_out32(0x601008f0,0x4);
	io_out32(0x601008f4,0xc);
	io_out32(0x601008f8,0x4);
	io_out32(0x601008fc,0x0);

	io_out32(0x60100904,0x11E02);
	io_out32(0x60100400,0x5A000001);

    return 0;

#else

    uint32_t action;

    if (RESET_TO_DL == mode)
    {
        action = RESET_DL_MODE;   /* ipc_m3a7_msg.h: 3 */
    }
    else
    {
        action = RESET_NORMAL;    /* ipc_m3a7_msg.h: 0 */
    }

    io_printf("reset_mode_set: mode=%d, send action=%lu to CM3\r\n",
              (int)mode, (unsigned long)action);

    return pwr_common_send_reset_no_state(action);

#endif /* U560_RECOVERY_FULL_HYPERRAM */
}

void reset_mode_set(reset_type mode)
{
    (void)reset_mode_request(mode);
}

/******************************************************************************
*
* This function  is to get soc start mode
*
* @param
*
* @return
*
*
* @note		None
*
*******************************************************************************/

reset_type start_mode_get(void)
{

	return io_in32(AON_RESET_MODE);

}


