/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_function.c
Description : USB device function registration and control transfers.
History:
***************************************************************************/

#include "usb_function.h"
#include "usb_cdc_handle.h"
#include "usb_ch9_desc.h"
#include "task.h"
#include "usb_rndis_core.h"
extern volatile uint32_t ulPortInterruptNesting;
#include <string.h>

#define USB_FUNCTION_MAX 8
static const struct usb_function *functions[USB_FUNCTION_MAX];
static unsigned count;
static volatile unsigned link_epoch;
struct Usb_DevData *usb_function_device(void) { return &UsbInstance; }
u8 *usb_function_control_buffer(void) { return UsbHandleInfo.Reply; }
void usb_function_control_reply(struct Usb_DevData *dev, u32 length)
{
    Ep0SendStateInit(UsbHandleInfo.Reply,length);
    EpBufferSend(dev->PrivateData,0,UsbHandleInfo.Reply,length);
}
unsigned usb_function_epoch(void) { return link_epoch; }

static int owns(const struct usb_function *f, unsigned recipient, unsigned index)
{
    for (unsigned p=0; p+2<=f->descriptor_length; p+=f->descriptor[p]) {
        const u8 *d=f->descriptor+p;
        if (d[0]<2 || p+d[0]>f->descriptor_length) return 0;
        if (recipient==1 && d[1]==4 && d[0]>=9 && d[2]==index) return 1;
        if (recipient==2 && d[1]==5 && d[0]>=7 && d[2]==index) return 1;
    }
    return 0;
}

int usb_function_register(const struct usb_function *f)
{
    if (!f || !f->descriptor || count == USB_FUNCTION_MAX) return -1;
    for (unsigned p=0; p<f->descriptor_length;) {
        const u8 *d=f->descriptor+p;
        unsigned recipient;
        if (p+2>f->descriptor_length || d[0]<2 || p+d[0]>f->descriptor_length) return -1;
        recipient=d[1]==4 ? 1 : d[1]==5 ? 2 : 0;
        if ((recipient==1 && d[0]<9) || (recipient==2 && d[0]<7)) return -1;
        for (unsigned i=0; recipient && i<count; ++i)
            if (owns(functions[i],recipient,d[2])) return -1;
        p+=d[0];
    }
    functions[count++] = f;
    return 0;
}
int usb_function_active(void) { return count != 0; }
int usb_function_ready(void)
{
    for (unsigned i=0; i<count; ++i)
        if (functions[i]->ready && !functions[i]->ready()) return 0;
    return 1;
}
int usb_function_init(void)
{
    for (unsigned i=0; i<count; ++i)
        if (functions[i]->init && functions[i]->init()) return -1;
    return 0;
}
/* Configuration is transactional: stop every endpoint before any function
 * can reset its buffers, then open from the same descriptors sent to the host. */
static int function_endpoints(const struct usb_function *f, int enable)
{
    for (unsigned p=0; p<f->descriptor_length; p+=f->descriptor[p]) {
        const u8 *d=f->descriptor+p;
        if (d[1]!=5) continue;
        int ret;
        if (enable) {
            u16 mps=d[4] | ((u16)d[5]<<8);
            if ((d[3]&3)==2) mps=usbd_get_port_speed(0)==USB_SPEED_HIGH ? 512 : 64;
            ret=EpEnable(UsbInstance.PrivateData,d[2]&15,!!(d[2]&128),mps,d[3]&3);
        } else ret=EpDisable(UsbInstance.PrivateData,d[2]&15,!!(d[2]&128));
        if (ret) return ret;
    }
    return 0;
}
int usb_function_configure(u8 value)
{
    UsbHandleInfo.xUsbInitState=USB_NULL_MODE;
    usbCtrlClassType=TYPE_NONE;
    SetConfigDone(UsbInstance.PrivateData,0);
    UsbInstance.State=USB_STATE_ADDRESS;
    if (value>1 || usb_dc_faulted()) return -1;
    /* Freeze ISR resubmission before stopping the first endpoint. */
    usb_rndis_invalidate_tx(ulPortInterruptNesting != 0U);
    for (unsigned i=0; i<count; ++i)
        if (function_endpoints(functions[i],0)) return -1;
    for (unsigned i=0; i<count; ++i)
        if (functions[i]->configure && functions[i]->configure(0)) return -1;
    if (!value) return 0;
    for (unsigned i=0; i<count; ++i) {
        if (function_endpoints(functions[i],1)) goto rollback;
    }
    for (unsigned i=0; i<count; ++i) {
        if (functions[i]->configure && functions[i]->configure(1)) goto rollback;
    }
    UsbHandleInfo.xUsbInitState=USB_INIT_DONE;
    UsbInstance.State=USB_STATE_CONFIGURED;
    SetConfigDone(UsbInstance.PrivateData,1);
    return 0;
rollback:
    (void)usb_function_configure(0);
    return -1;
}
void usb_function_reset(int from_isr)
{
    if (!from_isr) taskENTER_CRITICAL();
    ++link_epoch;
    UsbHandleInfo.xUsbInitState=USB_NULL_MODE;
    SetConfigDone(UsbInstance.PrivateData,0);
    /* EP0 ownership belongs to the control dispatcher, never RNDIS. */
    usbCtrlClassType = TYPE_NONE;
    for (unsigned i=0; i<count; ++i)
        if (functions[i]->reset) functions[i]->reset(from_isr);
    if (!from_isr) taskEXIT_CRITICAL();
}
u32 usb_function_descriptor(u8 *b, u32 length, u32 capacity)
{
    u16 mps = usbd_get_port_speed(0)==USB_SPEED_HIGH ? 512 : 64;
    for (unsigned i=0; i<count; ++i) {
        const struct usb_function *f=functions[i];
        if (length > capacity || f->descriptor_length > capacity-length) return 0;
        memcpy(b+length,f->descriptor,f->descriptor_length);
        length+=f->descriptor_length;
        b[4]+=f->interfaces;
    }
    b[2]=(u8)length; b[3]=(u8)(length>>8);
    /* The composite owns speed-dependent descriptors for every function. */
    for (u32 p=0; p+2<=length && b[p]>=2; p+=b[p]) {
        if (p+b[p]>length) return 0;
        if (b[p+1]==5 && b[p]>=7 && (b[p+3]&3)==2) {
            b[p+4]=(u8)mps; b[p+5]=(u8)(mps>>8);
        }
    }
    return length;
}
int usb_function_setup(struct Usb_DevData *dev, SetupPacket *s)
{
    u8 *reply=UsbHandleInfo.Reply;
    u32 len=0;
    int invalid=0;
    if (!count) return 0;
    /* Device-recipient requests belong here, not in a class driver. */
    if (s->bRequestType==0 && s->bRequest==9) {
        if (s->wValue<=1 && !s->wIndex && !s->wLength) return 0;
        invalid=1;
    } else if (s->bRequestType==0x80 && s->bRequest==6 && (s->wValue>>8)==6) {
        invalid=s->wIndex || (s->wValue&255);
        Usb_Ch9SetupDevDescReply(dev,reply,USB_REQ_REPLY_LEN);
        reply[0]=10; reply[1]=6; reply[8]=1; reply[9]=0;
        len=s->wLength<10 ? s->wLength : 10;
    } else if (s->bRequestType==0x80 && s->bRequest==6 && (s->wValue>>8)==7) {
        invalid=s->wIndex || (s->wValue&255);
        len=Usb_Ch9SetupCfgDescReply(dev,reply,USB_REQ_REPLY_LEN);
        if (!len) invalid=1;
        reply[1]=7;
        for (u32 p=0; p+2<=len && reply[p]>=2; p+=reply[p]) {
            if (p+reply[p]>len) { invalid=1; break; }
            if (reply[p+1]==5 && reply[p]>=7 && (reply[p+3]&3)==2) {
                reply[p+4]=usbd_get_port_speed(0)==USB_SPEED_HIGH ? 64 : 0;
                reply[p+5]=usbd_get_port_speed(0)==USB_SPEED_HIGH ? 0 : 2;
            }
        }
        if (len>s->wLength) len=s->wLength;
    } else {
        for (unsigned i=0; i<count; ++i)
            if (owns(functions[i],s->bRequestType&0x1f,s->wIndex) &&
                functions[i]->setup && functions[i]->setup(dev,s)) return 1;
        return 0;
    }
    if (invalid) Ep0StallRestart(dev->PrivateData);
    else { Ep0SendStateInit(reply,len); EpBufferSend(dev->PrivateData,0,reply,len); }
    return 1;
}
