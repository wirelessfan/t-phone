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
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
#include "usb_msc.h"
#include "sd_usb_storage.h"
#include "dw_usb2_hw.h"
#include "task.h"

static const u8 disk_descriptor[] = {
    9,4,USB_MSC_INTERFACE,0,2,8,6,0x50,0,
    7,5,0x80|USB_MSC_IN_EP,2,0,2,0,
    7,5,USB_MSC_OUT_EP,2,0,2,0
};
static const struct usb_function disk_function = {
    disk_descriptor,sizeof(disk_descriptor),1,
    usb_msc_init,usb_msc_setup,usb_msc_configure,usb_msc_disconnect,usb_msc_media_initialized
};
static int deferred_attach;
static const struct usb_dc_profile disk_profile = {
    .flags=USB_DC_FIXED_CONFIG|USB_DC_DMA_STOP|USB_DC_DEFER_ATTACH,
    .extra_in=1U<<USB_MSC_IN_EP, .extra_out=1U<<USB_MSC_OUT_EP,
    .no_auto_zlp=1U<<USB_MSC_IN_EP,
    .tx_fifo_bytes={[13]=CONFIG_USB_DWC2_TX13_FIFO_SIZE,[USB_MSC_IN_EP]=512},
    .link_result=sd_usb_link_result
};
static void attach_worker(void *arg)
{
    unsigned session=(unsigned)(uintptr_t)arg;
    while (session==usb_function_epoch() && !usb_function_ready())
        vTaskDelay(pdMS_TO_TICKS(10));
    vTaskDelay(pdMS_TO_TICKS(250));
    taskENTER_CRITICAL();
    if (session==usb_function_epoch() && usb_function_ready())
        sd_usb_link_result(Usb_Start(UsbInstance.PrivateData)==XST_SUCCESS);
    taskEXIT_CRITICAL();
    vTaskDelete(NULL);
}
#endif

int usb_composite_prepare(void)
{
    if (usb_builtin_functions_register()) return -1;
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    if (sd_usb_mode()) {
        sd_usb_storage_bind(USB_MSC_IN_EP,USB_MSC_OUT_EP,USB_MSC_INTERFACE);
        if (usb_function_register(&disk_function)) return -1;
        usb_dc_set_profile(&disk_profile);
        deferred_attach=1;
    }
#endif
    return 0;
}
int usb_composite_start(void)
{
    int result;
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    if (deferred_attach) {
        result=xTaskCreate(attach_worker,"usb_attach",configMINIMAL_STACK_SIZE*2,
                           (void *)(uintptr_t)usb_function_epoch(),tskIDLE_PRIORITY+2,NULL)==pdPASS ? 0 : -1;
    } else
#endif
        result=Usb_Start(UsbInstance.PrivateData);
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
    sd_usb_link_result(result==XST_SUCCESS);
#endif
    return result;
}
