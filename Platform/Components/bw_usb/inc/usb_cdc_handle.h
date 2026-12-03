/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_cdc_handle.h
Description : USB serial channels and device mode control.
History:
***************************************************************************/

#ifndef _XUSB_CDC_HANDLE_H_
#define _XUSB_CDC_HANDLE_H_

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "stream_buffer.h"
#include "timers.h"
#include "usb_trace_if.h"
#include "usb_wrapper.h"

#define VCP_STATE_OPEN 0x0u
#define VCP_STATE_CLOSE 0x1u

#define USB_NULL_MODE 0u
#define USB_INIT_DONE 1u
#define USB_POLL_MODE 2u

#define U560_USB_PROFILE_VCP        0
#define U560_USB_PROFILE_RNDIS_ONLY 1
#define U560_USB_PROFILE_FULL       2

#define U560_USB_NET_MODE_RNDIS     0
#define U560_USB_NET_MODE_ECM       1

#ifndef U560_USB_PROFILE
#define U560_USB_PROFILE U560_USB_PROFILE_FULL
#endif

#ifndef U560_USB_NET_MODE
#define U560_USB_NET_MODE U560_USB_NET_MODE_RNDIS
#endif

#define U560_USB_RNDIS_MODE_BRIDGE     0
#define U560_USB_RNDIS_MODE_STANDALONE 1

#ifndef U560_USB_RNDIS_MODE
#define U560_USB_RNDIS_MODE U560_USB_RNDIS_MODE_STANDALONE
#endif

typedef union usb_phyt_tune {
	uint32_t val;
	struct {
		uint32_t txPREEMPLUSEtune0 : 1;
		uint32_t txPREEAMPAMPtune0 : 2;
		uint32_t txPREStune0 : 2;
		uint32_t txPRIStune0 : 2;
		uint32_t txVREFtune0 : 4;
		uint32_t txFSLStune0 : 4;
		uint32_t txHSVtune0 : 2;
		uint32_t recv : 15;
	}tune;

}usb_phyt_tune_t;

typedef enum
{
    USB_DEVICE_MODE_RUNTIME = 0,
    USB_DEVICE_MODE_DOWNLOAD = 1
} usb_device_mode_t;

typedef enum u560_usb_trace_vcp_mode
{
    U560_USB_TRACE_VCP_MODE_CPLOG = 0,
    U560_USB_TRACE_VCP_MODE_SIMPLE = 1
} u560_usb_trace_vcp_mode_t;

enum classType
{
    TYPE_NONE = 0,
    TYPE_RNDIS,
    TYPE_VCP
};

typedef struct usb_RNDIS
{
    uint16_t rx_state;
    uint16_t tx_state;
    uint32_t txMaxTransferPktNum;
    uint32_t rxSize;
    uint32_t packet_filter;
    uint8_t *encapsulated_recvbuf;
    uint8_t *encapsulated_sndbuf;
    void *xUsbInstancePtr;
    /* Host receive budget from RNDIS INIT; zero before negotiation/reset. */
    uint32_t hostMaxTransferSize;
} USB_RNDIS_HANDLE_INFO;

typedef struct usbctrl_diag
{
    uint32_t state;
    uint32_t rxSize;
    uint8_t *rxData;
    void *xUsbInstancePtr;
} COM_DIAG_HANDLE_INFO;

typedef struct usbctrl_At
{
    uint16_t rxSize;
    uint16_t txSize;
    uint8_t *rxData;
    uint8_t *txData;
    void *xUsbInstancePtr;
} COM_AT_HANDLE_INFO;

typedef struct devUsb
{
    SemaphoreHandle_t xUsbSemaphore;
    uint8_t xUsbLogVCPState;
    uint8_t xUsbInitState;
    uint16_t xUsbPollState;
    UsbTxCompleteCallBack_t pUsbTransDoneCb;
    void *pPara;
    uint8_t xUsbCmd[256];
    uint32_t logCmdSize;
    uint32_t intCnt;
    uint32_t msgCnt;
    void *xUsbInstancePtr;
    uint8_t Reply[USB_REQ_REPLY_LEN];
    uint8_t xusb_cdc_line_coding[8];
    uint8_t notify_report[8];
    uint8_t encapsulated_buffer[120];
} USB_HANDLE_INFO;

extern u32 usbCtrlClassType;

extern USB_HANDLE_INFO UsbHandleInfo;
extern COM_DIAG_HANDLE_INFO ComDiagHandleInfo;
extern COM_AT_HANDLE_INFO ComAtHandleInfo;
extern USB_RNDIS_HANDLE_INFO RndisHandleInfo;
extern struct Usb_DevData UsbInstance;

int UsbVcpInit(void);
int UsbSetDeviceMode(usb_device_mode_t mode);
usb_device_mode_t UsbGetDeviceMode(void);
int u560_usb_init(void);
void u560_usb_crash_poll_once(void);
void u560_usb_crash_poll_forever(void);
int u560_usb_profile(void);
int u560_usb_profile_is_vcp(void);
int u560_usb_profile_uses_rndis(void);
int u560_usb_profile_is_full(void);
int u560_usb_net_is_ecm(void);
/* Runtime override for the USB net mode (RNDIS/ECM). Applied before
 * u560_usb_init(); value uses U560_USB_NET_MODE_RNDIS / _ECM. */
void u560_usb_net_mode_set(int mode);
int u560_usb_net_mode_get(void);
int u560_usb_transport_ready(void);
u560_usb_trace_vcp_mode_t u560_usb_trace_vcp_mode_get(void);
/* Returns XST_FAILURE while any Trace VCP sender still owns Trace IN. */
int u560_usb_trace_vcp_mode_set(u560_usb_trace_vcp_mode_t mode);
const char *u560_usb_trace_vcp_mode_name(u560_usb_trace_vcp_mode_t mode);

COM_DIAG_HANDLE_INFO *getComDiagHandleInfoPtr(void);
COM_AT_HANDLE_INFO *getComAtHandleInfoPtr(void);
USB_RNDIS_HANDLE_INFO *getRndisHandleInfoPtr(void);
void *getUsbDevInstance(void);

void usb_hotplug_on_event(uint8_t plug_level);
uint8_t usb_hotplug_get_state(void);

#endif /* _XUSB_CDC_HANDLE_H_ */
