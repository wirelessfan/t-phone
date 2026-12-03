/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_composite.c
Description : Interface and endpoint assignments for the composite USB device.
History:
***************************************************************************/

/* Product composition: stable interface/endpoint allocation, independent
 * of BOT/SCSI. Existing CDC/RNDIS interfaces keep their host bindings. */
#include "usb_function.h"
#include "usb_builtin_functions.h"
#include "usb_composite.h"
#include "usb_dc_profile.h"
#include "usb_cdc_handle.h"
#include "basic_state.h"

int usb_composite_prepare(void)
{
    if (usb_builtin_functions_register()) return -1;
    return 0;
}
int usb_composite_start(void)
{
    int result;
        result=Usb_Start(UsbInstance.PrivateData);
    return result;
}
