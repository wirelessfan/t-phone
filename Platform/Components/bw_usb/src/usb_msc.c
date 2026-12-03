/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : usb_msc.c
Description : USB mass storage mode transitions.
History:
***************************************************************************/

/* CherryUSB MSC adapter: queue/lifetime, DMA bounce buffers and storage only.
 * BOT/SCSI lives in Platform/ThirdParty/CherryUSB/class/msc/usbd_msc.c. */
#include "usb_msc.h"
#if defined(ENABLE_U560_SD) && ENABLE_U560_SD == 1
#include "usb_function.h"
#include "usb_msc_storage.h"
#include "cherry_msc_port.h"
#include "platform_config.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include <string.h>
#define CHUNK_SIZE 4096U
static unsigned MSC_IN, MSC_OUT, interface_number;
static const struct usb_msc_storage *storage;
static struct usbd_interface msc_intf;
static struct usbd_endpoint endpoints[2];
enum { EV_CONFIG, EV_RESET, EV_BOT_RESET, EV_CLEAR, EV_IN, EV_OUT };
typedef struct { uint32_t epoch, kind, value; } msc_event_t;
static QueueHandle_t events;
static volatile uint32_t epoch;
static uint32_t work_epoch, media_epoch, command_media_epoch;
static volatile int configured, leaving, io_busy, media_initialized, queue_fault, ejected;
static int present=-1, attention, reset_clear;
static uint8_t *rx_target;
static uint32_t rx_length;
static int rx_pending;
USB_NOCACHE_RAM_SECTION ALIGNMENT_CACHELINE static uint8_t rx_dma[CHUNK_SIZE];
USB_NOCACHE_RAM_SECTION ALIGNMENT_CACHELINE static uint8_t tx_dma[CHUNK_SIZE];
void usb_msc_bind(const struct usb_msc_storage *ops,unsigned in_ep,unsigned out_ep,unsigned interface)
{ storage=ops; MSC_IN=in_ep; MSC_OUT=out_ep; interface_number=interface; }
u8 usb_msc_interface(void) { return interface_number; }
int usb_msc_media_initialized(void) { return media_initialized && !leaving; }
int usb_msc_can_leave(void) { return !storage || (!io_busy && (!configured || ejected || !storage->present())); }
int usb_msc_begin_leave(void)
{
    taskENTER_CRITICAL();
    int allowed=usb_msc_can_leave();
    if (allowed) leaving=1;
    taskEXIT_CRITICAL();
    return allowed;
}
void usb_msc_cancel_leave(void) { leaving=0; }
static int live(void) { return work_epoch==epoch && configured && !queue_fault && !usb_dc_faulted(); }
static void post(uint32_t kind, uint32_t value, int from_isr)
{
    msc_event_t e = {epoch, kind, value};
    BaseType_t wake = pdFALSE;
    if (!events) return;
    /* These callers have advanced epoch with USB interrupts excluded. All
     * queued completions belong to the old session; discard them so a full
     * queue cannot lose the reset/configuration needed after replug. */
    if (kind == EV_RESET || kind == EV_CONFIG || kind == EV_BOT_RESET) {
        msc_event_t stale;
        if (from_isr) {
            while (xQueueReceiveFromISR(events, &stale, &wake) == pdPASS) {}
        } else {
            while (xQueueReceive(events, &stale, 0) == pdPASS) {}
        }
        queue_fault = 0;
    }
    if (from_isr) {
        if (xQueueSendFromISR(events, &e, &wake) != pdPASS) queue_fault = 1;
        portYIELD_FROM_ISR(wake);
    } else if (xQueueSend(events, &e, 0) != pdPASS) queue_fault = 1;
}
static void in_done(void *ref, u32 requested, u32 actual) { (void)ref; (void)requested; post(EV_IN, actual, 1); }
static void out_done(void *ref, u32 requested, u32 actual) { (void)ref; (void)requested; post(EV_OUT, actual, 1); }
void usb_msc_bus_reset(void)
{
    if (!storage) return;
    ++epoch;
    configured = 0;
    post(EV_RESET, 0, 1);
}
void usb_msc_disconnect(int from_isr)
{
    if (!storage) return;
    if (!from_isr) taskENTER_CRITICAL();
    ++epoch;
    configured = 0;
    post(EV_RESET, 0, from_isr);
    if (!from_isr) taskEXIT_CRITICAL();
}

void cherry_add_endpoint(uint8_t bus,struct usbd_endpoint *ep)
{ (void)bus; endpoints[!!(ep->ep_addr&128)]=*ep; }
int cherry_set_stall(uint8_t bus,uint8_t ep)
{
    (void)bus;
    taskENTER_CRITICAL();
    int ret=live() ? usbd_ep_set_stall(ep) : -1;
    taskEXIT_CRITICAL();
    return ret;
}
static void transport_fault(void)
{
    cherry_set_stall(0,MSC_OUT); cherry_set_stall(0,128|MSC_IN);
    queue_fault=1;
}
static int arm_read(void)
{
    int ret=-1;
    taskENTER_CRITICAL();
    if (live() && !reset_clear) {
        if (IsEpStalled(usb_function_device()->PrivateData,MSC_OUT,USB_EP_DIR_OUT)) ret=0;
        else {
            unsigned mps=usbd_get_port_speed(0)==USB_SPEED_HIGH ? 512 : 64;
            unsigned length=(rx_length+mps-1)/mps*mps;
            ret=EpBufferRecv(usb_function_device()->PrivateData,MSC_OUT,rx_dma,length);
            if (!ret) rx_pending=0;
        }
    }
    taskEXIT_CRITICAL();
    return ret;
}
int cherry_start_read(uint8_t bus,uint8_t ep,uint8_t *buf,uint32_t length)
{
    (void)bus;
    if (ep!=MSC_OUT || !buf || !length || length>sizeof(rx_dma)) return -1;
    rx_target=buf; rx_length=length; rx_pending=1;
    int ret=arm_read();
    if (ret && live()) transport_fault();
    return ret;
}
int cherry_start_write(uint8_t bus,uint8_t ep,const uint8_t *buf,uint32_t length)
{
    (void)bus;
    if (ep!=(128|MSC_IN) || length>sizeof(tx_dma) || (!buf && length)) return -1;
    int ret=-1;
    taskENTER_CRITICAL();
    if (live()) {
        if (length) memcpy(tx_dma,buf,length);
        ret=EpBufferSend(usb_function_device()->PrivateData,MSC_IN,tx_dma,length);
    }
    taskEXIT_CRITICAL();
    if (ret && live()) transport_fault();
    return ret;
}
static void media_poll(void)
{
    if (leaving) return;
    int now=storage->present();
    if (now!=present) {
        ++media_epoch;
        attention=present>=0;
        present=now;
        if (now) { io_busy=1; storage->prepare(); io_busy=0; }
    }
}
void usbd_msc_get_cap(uint8_t bus,uint8_t lun,uint32_t *blocks,uint32_t *size)
{
    (void)bus; (void)lun;
    *blocks=0; *size=512;
    if (storage && present && !leaving) storage->get_cap(blocks,size);
    if (*size!=512) { *blocks=0; *size=512; }
}
uint32_t cherry_media_status(uint8_t bus)
{
    (void)bus;
    media_poll();
    uint32_t blocks,size;
    usbd_msc_get_cap(0,0,&blocks,&size);
    if (!live() || leaving || !present || !blocks) return 0x023a00;
    if (attention) { attention=0; return 0x062800; }
    return 0;
}
static int storage_io(int write,uint32_t sector,uint8_t *buf,uint32_t length)
{
    media_poll();
    uint32_t blocks,size;
    usbd_msc_get_cap(0,0,&blocks,&size);
    taskENTER_CRITICAL();
    int allowed=live() && !leaving && present && command_media_epoch==media_epoch &&
        length && !(length%512) && sector<blocks && length/512<=blocks-sector;
    if (allowed) io_busy=1;
    taskEXIT_CRITICAL();
    if (!allowed) return -1;
    int ret=write ? storage->write(sector,buf,length) : storage->read(sector,buf,length);
    io_busy=0;
    return live() && storage->present() ? ret : -1;
}
int usbd_msc_sector_read(uint8_t bus,uint8_t lun,uint32_t sector,uint8_t *buf,uint32_t length)
{ (void)bus; (void)lun; return storage_io(0,sector,buf,length); }
int usbd_msc_sector_write(uint8_t bus,uint8_t lun,uint32_t sector,uint8_t *buf,uint32_t length)
{ (void)bus; (void)lun; return storage_io(1,sector,buf,length); }
static void process_event(msc_event_t e)
{
    if (e.epoch!=epoch || usb_dc_faulted()) return;
    work_epoch=e.epoch;
    if (queue_fault) {
        taskENTER_CRITICAL();
        if (work_epoch==epoch && !usb_dc_faulted()) {
            usbd_ep_set_stall(MSC_OUT);
            usbd_ep_set_stall(128|MSC_IN);
        }
        taskEXIT_CRITICAL();
        return;
    }
    switch(e.kind) {
    case EV_RESET:
        rx_pending=reset_clear=0; ejected=0;
        msc_intf.notify_handler(0,CHERRY_RESET,NULL);
        break;
    case EV_CONFIG:
    case EV_BOT_RESET:
        rx_pending=reset_clear=0;
        if (e.kind==EV_BOT_RESET) {
            struct usb_setup_packet request={0x21,0xff,0,interface_number,0};
            uint8_t dummy=0,*reply=&dummy;
            uint32_t length=0;
            msc_intf.class_interface_handler(0,&request,&reply,&length);
            taskENTER_CRITICAL();
            if (live()) {
                unsigned mps=usbd_get_port_speed(0)==USB_SPEED_HIGH ? 512 : 64;
                if (EpEnable(usb_function_device()->PrivateData,MSC_IN,USB_EP_DIR_IN,mps,USB_EP_TYPE_BULK) ||
                    EpEnable(usb_function_device()->PrivateData,MSC_OUT,USB_EP_DIR_OUT,mps,USB_EP_TYPE_BULK)) queue_fault=1;
                if (e.value&1) usbd_ep_set_stall(128|MSC_IN);
                if (e.value&2) usbd_ep_set_stall(MSC_OUT);
            }
            taskEXIT_CRITICAL();
            reset_clear=3;
        } else {
            msc_intf.notify_handler(0,CHERRY_RESET,NULL);
            if (live()) msc_intf.notify_handler(0,CHERRY_CONFIGURED,NULL);
        }
        break;
    case EV_CLEAR:
        taskENTER_CRITICAL();
        if (live()) usbd_ep_clear_stall(e.value);
        taskEXIT_CRITICAL();
        if (reset_clear) {
            reset_clear &= ~(e.value==(128|MSC_IN) ? 1 : 2);
            if (!reset_clear && live()) msc_intf.notify_handler(0,CHERRY_CONFIGURED,NULL);
        } else if (live()) {
            usbd_msc_clear_halt(0,e.value);
            if (rx_pending && e.value==MSC_OUT) arm_read();
        }
        break;
    case EV_OUT:
        if (!live() || !rx_target || e.value>sizeof(rx_dma)) break;
        /* CBW oversized packets reach the upstream length validator. Data
         * transfers must be complete sectors; never pass short writes to SD. */
        if (rx_length!=31 && e.value!=rx_length) { transport_fault(); break; }
        memcpy(rx_target,rx_dma,e.value<rx_length ? e.value : rx_length);
        if (rx_length==31) { media_poll(); command_media_epoch=media_epoch; }
        endpoints[0].ep_cb(0,MSC_OUT,e.value);
        break;
    case EV_IN:
        if (live()) endpoints[1].ep_cb(0,128|MSC_IN,e.value);
        break;
    }
    if (work_epoch==epoch) ejected=usbd_msc_get_popup(0);
}
static void worker(void *arg)
{
    (void)arg;
    media_poll();
    usbd_msc_init_intf(0,&msc_intf,MSC_OUT,128|MSC_IN);
    msc_intf.notify_handler(0,CHERRY_INIT,NULL);
    media_initialized=1;
    for (;;) {
        msc_event_t e;
        if (xQueueReceive(events,&e,pdMS_TO_TICKS(100))==pdPASS) process_event(e);
        else media_poll();
    }
}
int usb_msc_init(void)
{
    if (!storage) return 0;
    events=xQueueCreate(12,sizeof(msc_event_t));
    if (!events) return -1;
    if (xTaskCreate(worker,"usb_msc",configMINIMAL_STACK_SIZE*4,NULL,tskIDLE_PRIORITY+2,NULL)!=pdPASS) {
        vQueueDelete(events); events=NULL; return -1;
    }
    SetEpHandler(usb_function_device()->PrivateData,MSC_IN,USB_EP_DIR_IN,in_done);
    SetEpHandler(usb_function_device()->PrivateData,MSC_OUT,USB_EP_DIR_OUT,out_done);
    return 0;
}
int usb_msc_configure(u8 value)
{
    if (!storage) return 0;
    if (usb_dc_faulted()) return -1;
    ++epoch; configured=!!value;
    post(configured ? EV_CONFIG : EV_RESET,0,1);
    return 0;
}
/* Only consume requests addressed to this interface or its bulk endpoints. */
int usb_msc_setup(struct Usb_DevData *dev, SetupPacket *s)
{
    uint8_t *reply=usb_function_control_buffer();
    uint32_t len=0;
    int invalid=0;
    if (!storage) return 0;
    if ((s->bRequestType & 0x1f)==1 && s->wIndex==usb_msc_interface()) {
        invalid=!configured || s->wValue;
        if (s->bRequestType==0xa1 && s->bRequest==0xfe) {
            invalid |= s->wLength!=1;
            if (!invalid) {
                struct usb_setup_packet request={s->bRequestType,s->bRequest,s->wValue,s->wIndex,s->wLength};
                invalid=msc_intf.class_interface_handler(0,&request,&reply,&len)!=0;
            }
        } else if (s->bRequestType==0x21 && s->bRequest==0xff) {
            invalid |= s->wLength!=0;
            if (!invalid) {
                uint32_t halts = (IsEpStalled(dev->PrivateData,MSC_IN,USB_EP_DIR_IN) ? 1U : 0U) |
                                 (IsEpStalled(dev->PrivateData,MSC_OUT,USB_EP_DIR_OUT) ? 2U : 0U);
                ++epoch;
                if (EpDisable(dev->PrivateData,MSC_IN,USB_EP_DIR_IN) != 0 ||
                    EpDisable(dev->PrivateData,MSC_OUT,USB_EP_DIR_OUT) != 0) {
                    configured=0;
                    invalid=1;
                } else post(EV_BOT_RESET,halts,1);
            }
        } else if (s->bRequestType==0x81 && s->bRequest==10) {
            invalid |= s->wLength!=1; reply[0]=0; len=1;
        } else if (s->bRequestType==1 && s->bRequest==11) {
            invalid |= s->wLength!=0;
        } else if (s->bRequestType==0x81 && s->bRequest==0) {
            invalid |= s->wLength!=2; reply[0]=reply[1]=0; len=2;
        } else invalid=1;
    } else if (s->bRequestType==2 && s->bRequest==1 &&
               (s->wIndex==(0x80|MSC_IN) || s->wIndex==MSC_OUT)) {
        invalid=s->wValue || s->wLength || !configured;
        if (!invalid) post(EV_CLEAR,s->wIndex,1);
    } else return 0;
    if (invalid) { Ep0StallRestart(dev->PrivateData); return 1; }
    usb_function_control_reply(dev,len);
    return 1;
}
#endif
