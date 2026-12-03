/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_ch9_desc.h
Description : Descriptor responses for USB Chapter 9 requests.
History:
***************************************************************************/

#ifndef _USB_CH9_DESC_H
#define _USB_CH9_DESC_H

#ifdef __cplusplus
extern "C" {
#endif

#include "basic_types.h"
#include "usb_ch9.h"

#ifdef __ICCARM__
#pragma pack(push, 1)
#endif

typedef struct {
    USB_STD_IF_DESC cifCfg;
    USB_CDC_HEADER_DESC cdcHdr;
    USB_CDC_CALL_MANAGEMENT_DESC cdcCallMgmt;
    USB_CDC_ACM_DESC cdcAcm;
    USB_CDC_UNION_DESC cdcUnion;
    USB_STD_EP_DESC cepCfg;
    USB_STD_IF_DESC difCfg;
    USB_STD_EP_DESC depIn;
    USB_STD_EP_DESC depOut;
} attribute(USB_VCP_FUNC_CONFIG);

typedef struct {
    USB_STD_IF_DESC difCfg;
    USB_STD_EP_DESC depIn;
    USB_STD_EP_DESC depOut;
} attribute(USB_VCP_CONFIG_LIGHT);

typedef struct {
    USB_STD_IF_DESC cifCfg;
    USB_CDC_HEADER_DESC cdcHdr;
    USB_CDC_CALL_MANAGEMENT_DESC cdcCallMgmt;
    USB_CDC_ACM_DESC cdcAcm;
    USB_CDC_UNION_DESC cdcUnion;
    USB_STD_EP_DESC cepCfg;
    USB_STD_IF_DESC difCfg;
    USB_STD_EP_DESC depIn;
    USB_STD_EP_DESC depOut;
} attribute(USB_RNDIS_CFG);

typedef struct {
    USB_STD_IF_DESC cifCfg;
    USB_CDC_HEADER_DESC cdcHdr;
    USB_CDC_UNION_DESC cdcUnion;
    USB_CDC_ETH_FUNC_DESC cdcEthFunc;
    USB_STD_EP_DESC cepCfg;
    USB_STD_IF_DESC difCfg0;
    USB_STD_IF_DESC difCfg1;
    USB_STD_EP_DESC depIn;
    USB_STD_EP_DESC depOut;
} attribute(USB_ECM_CFG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_IF_ASSOC_DESC iad_rndis;
    USB_RNDIS_CFG conf_rndis;
} attribute(USB_RNDIS_ONLY_CONFIG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_IF_ASSOC_DESC iad_rndis;
    USB_RNDIS_CFG conf_rndis;
    USB_VCP_CONFIG_LIGHT vcp0;
} attribute(USB_RNDIS_APDIAG_CONFIG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_ECM_CFG conf_ecm;
} attribute(USB_ECM_ONLY_CONFIG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_IF_ASSOC_DESC iad0;
    USB_VCP_FUNC_CONFIG vcp0;
} attribute(USB_VCP_CONFIG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_IF_ASSOC_DESC iad_rndis;
    USB_RNDIS_CFG conf_rndis;
    USB_VCP_CONFIG_LIGHT vcp0;
    USB_VCP_CONFIG_LIGHT vcp1;
    USB_VCP_CONFIG_LIGHT vcp2;
} attribute(USB_RNDIS_CONFIG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_ECM_CFG conf_ecm;
    USB_VCP_CONFIG_LIGHT vcp0;
    USB_VCP_CONFIG_LIGHT vcp1;
    USB_VCP_CONFIG_LIGHT vcp2;
} attribute(USB_ECM_CONFIG);

typedef struct {
    USB_STD_CFG_DESC stdCfg;
    USB_IF_ASSOC_DESC iad0;
    USB_VCP_FUNC_CONFIG vcp0;
    USB_IF_ASSOC_DESC iad1;
    USB_VCP_FUNC_CONFIG vcp1;
    USB_IF_ASSOC_DESC iad2;
    USB_VCP_FUNC_CONFIG vcp2;
} attribute(USB_CONFIG);

#ifdef __ICCARM__
#pragma pack(pop)
#endif

u32 Usb_Ch9SetupDevDescReply(struct Usb_DevData *InstancePtr, u8 *BufPtr, u32 BufLen);
u32 Usb_Ch9SetupCfgDescReply(struct Usb_DevData *InstancePtr, u8 *BufPtr, u32 BufLen);
u32 Usb_Ch9SetupBosDescReply(u8 *BufPtr, u32 BufLen);
u32 Usb_Ch9SetupStrDescReply(struct Usb_DevData *InstancePtr, u8 *BufPtr, u32 BufLen, u8 Index);
s32 Usb_SetConfiguration(struct Usb_DevData *InstancePtr, SetupPacket *Ctrl);
s32 Usb_SetConfigurationApp(struct Usb_DevData *InstancePtr, SetupPacket *Ctrl);

#ifdef __cplusplus
}
#endif

#endif /* USB_CH9_DESC_H */
