/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : dw_usbd_core.h
Description : DesignWare USB device controller operations.
History:
***************************************************************************/

#ifndef _DW_USBD_CORE_H__
#define _DW_USBD_CORE_H__

#include <stdint.h>
#include "basic_types.h"
#include "dw_usb2_hw.h"

/*lint -save -e**/
#ifdef __cplusplus
extern "C" {
#endif

#define USBD_DELAY_TIME_AFTER_FORCE_DEV_MODE        25

enum usbd_event_type {
    /* USB DCD IRQ */
    USBD_EVENT_ERROR,        /** USB error reported by the controller */
    USBD_EVENT_RESET,        /** USB reset */
    USBD_EVENT_SOF,          /** Start of Frame received */
    USBD_EVENT_CONNECTED,    /** USB connected*/
    USBD_EVENT_DISCONNECTED, /** USB disconnected */
    USBD_EVENT_SUSPEND,      /** USB connection suspended by the HOST */
    USBD_EVENT_RESUME,       /** USB connection resumed by the HOST */

    /* USB DEVICE STATUS */
    USBD_EVENT_CONFIGURED,        /** USB configuration done */
    USBD_EVENT_SET_INTERFACE,     /** USB interface selected */
    USBD_EVENT_SET_REMOTE_WAKEUP, /** USB set remote wakeup */
    USBD_EVENT_CLR_REMOTE_WAKEUP, /** USB clear remote wakeup */
    USBD_EVENT_UNKNOWN
};

enum usb_ctl_status {
    USB_CTL_IDLE = 0U,                                                  /*!< USB control transfer idle state */
    USB_CTL_DATA_IN,                                                    /*!< USB control transfer data in state */
    USB_CTL_LAST_DATA_IN,                                               /*!< USB control transfer last data in state */
    USB_CTL_DATA_OUT,                                                   /*!< USB control transfer data out state */
    USB_CTL_LAST_DATA_OUT,                                              /*!< USB control transfer last data out state */
    USB_CTL_STATUS_IN,                                                  /*!< USB control transfer status in state*/
    USB_CTL_STATUS_OUT                                                  /*!< USB control transfer status out state */
};

enum usb_reset_status {
    RST_START_REQ,
    RST_START_DONE,
    RST_DISCONNET,
    RST_RECONNET,  /*timer*/
    RST_RECONDONE,
    RST_USB_RECONNECT, /*usb unplug*/
    RST_USB_RECONNECT_DONE,
    RST_USB_PLUG,
    RST_USB_UNPLUG,
    RST_USB_SET_ADRESS,
    RST_USB_SET_PWRDNE,
    RST_USB_BY_HOST
};

enum usb_event_type_to_admin {
    USBD_EVENT_TYPE_RESET_DISCONN,
    USBD_EVENT_TYPE_RESET_CONN,
    USBD_EVENT_TYPE_RESET_PLUG,
    USBD_EVENT_TYPE_RESET_UNPLUG,
    USBD_EVENT_TYPE_RESET_STOP_TIMER,
    USBD_EVENT_TYPE_RESET_FROM_HOST,
    USBD_EVENT_TYPE_RESET_FROM_TIMEROUT,
    USBD_EVENT_TYPE_RNDIS_KEEP_ALIVE,
    USBD_EVENT_TYPE_RNDIS_HALT,
    USBD_EVENT_TYPE_RESET_IDENTY_LINK
};

enum usb_os_type_to_admin {
    USBD_OS_WIN,
    USBD_OS_LINUX
};


/**
 * @brief USB Endpoint Configuration.
 *
 * Structure containing the USB endpoint configuration.
 */
struct usbd_endpoint_cfg {
    uint8_t ep_addr; /* Endpoint addr with direction */
    uint8_t ep_type; /* Endpoint type */
    uint16_t ep_mps; /* Endpoint max packet size */
    uint8_t ep_mult; /* Endpoint additional transcations in micro frame */
};



/**
 * USB Standard Control Request
 */
typedef struct {
	u8  bRequestType;
	u8  bRequest;
	u16 wValue;
	u16 wIndex;
	u16 wLength;
} __attribute__ ((packed)) SetupPacket; /*lint !e102 !e10*/


/**
 * This typedef contains configuration information for the USB
 * device.
 */
typedef struct {
    u16 DeviceId;		/**< Unique ID of controller */
    u32 BaseAddress;	/**< Core register base address */
	u8 IsCacheCoherent;	/**< Describes whether Cache Coherent or not */
	u8 EnableSuperSpeed;	/**< Set to enable super speed support ,USB2 Not Support */
} Usbd_Config;  /*lint !e529 !e129*/

typedef Usbd_Config Usb_Config;/*lint !e808 !e10*/

/**
 * USB Hardware dev handler
 */
struct Usb_DevData {
	u8 Speed;
	u8 State;

	void *PrivateData;
};

typedef union {
    uint32_t ctrl32;

    struct {
        uint32_t xfer_size : 16; // [15:0] size
        uint32_t reserved  : 7;
        uint32_t pid       : 2;  // [24:23] PID
        uint32_t ioc       : 1;
        uint32_t sp        : 1;
        uint32_t l         : 1;
        uint32_t tx_sts    : 2;  // [29:28]
        uint32_t bs        : 2;  // [31:30]
    } in;

    struct {
        uint32_t xfer_size : 16; // [15:0] size
        uint32_t reserved  : 7;  // [22:16]
        uint32_t mtrf      : 1;  // [23] Muti Transfer
        uint32_t sr        : 1;  // [24] Setup Packet Received
        uint32_t ioc       : 1;
        uint32_t sp        : 1;
        uint32_t l         : 1;
        uint32_t rx_sts    : 2;  // [29:28]
        uint32_t bs        : 2;  // [31:30]
    } out;

} hw_desc_ctrl_t;

typedef struct {
	uint8_t *data;
	uint16_t size;
	uint16_t last_flag;
	void * callback_para;
}usb_request_cb;

typedef struct {
    hw_desc_ctrl_t  ctrl;
    uint32_t        buf_ptr;
} usb_xfer_desc_t;

/* Prepared in task context. Descriptors and payload stay immutable until
 * completion or a confirmed hardware stop. Caller serializes submit/reset. */
typedef struct {
    usb_xfer_desc_t *descs;
    uint32_t length;
    uint16_t count;
    void *cookie;
} usbd_sg_request;

int usbd_ep_submit_sg(uint8_t ep, const usbd_sg_request *request);

typedef struct {
	uint8_t *xfer_buf;
	uint16_t xfer_len;
	uint16_t last_req;
	uint8_t done;
	void * callback_para;
} usb_xfer_buf_t;

typedef struct {
    usb_xfer_desc_t *desc_list;
	usb_xfer_buf_t *buf_list;
    uint8_t num_descs;                 
    uint8_t current_desc_idx;
	uint8_t cfg_desc_num;
	uint8_t startinx;
	void (*done_callback)(void *,uint32_t);
} ep_sg_transfer_t;

/* Endpoint state */
struct dwc2_ep_state {
	uint16_t ep_mps;	/* Endpoint max packet size */
	uint8_t ep_type;	/* Endpoint type */
	uint8_t ep_stalled; /* Endpoint stall flag */
	uint8_t *xfer_buf;
	uint32_t xfer_len;
	uint32_t actual_xfer_len;
    const usbd_sg_request *sg_request;
	ep_sg_transfer_t ep_sg_xfter;
	void (*Handler)(void *, u32, u32);
					/** < User handler called
					 *   when data is sent for IN Ep
					 *   and received for OUT Ep
					 */
};

typedef struct dwc2_sg_mem{
	usb_xfer_desc_t *xfer_desc_mem;  /*uncached desc pool, set in usb_dc_low_level_init*/
	usb_xfer_buf_t xfer_buf_mem[SG_DESC_CONFIG_CNT];  /*map desc*/
	uint32_t used_cnt;
}usb_sg_memory_t;

/* Driver state */
struct dwc2_udc {
	SetupPacket *setup;             /*setup packet*/
	struct Usb_DevData *AppData;    /*global dev data*/
	struct dwc2_ep_state in_ep[USB_NUM_BIDIR_ENDPOINTS];  /*!< IN endpoint parameters*/
	struct dwc2_ep_state out_ep[USB_NUM_BIDIR_ENDPOINTS]; /*!< OUT endpoint parameters */
	void (*Chapter9)(struct Usb_DevData *, SetupPacket *);
	void (*ResetIntrHandler)(struct Usb_DevData *);
	void (*DisconnectIntrHandler)(struct Usb_DevData *);
	void *data_ptr;			/* pointer for storing applications data cdc*/

	usb_sg_memory_t sg_phys_addr;
	ep_sg_transfer_t setup_sg_xfter;
	u8 NumOutEps;
	u8 NumInEps;
	u8 Ep0State;
	u8 LinkState;
	u8 IsConfigDone;
	u8 Ep0_zlp;
	u8 Ep0_remainsize;
    u8 pp_setup_sel;
    SetupPacket *pp_setup[2];
    u32 Ep0_intflg;
	u8 * Ep0_databuf;

    u16 ResetState;
    u16 ResetDummyTst;
    u16 EnumStag;
    u16 Os;
	u32 SetAddress;
    u32 StartChck;
    void (*ResetUpperCallBack)(void *);

} ;


/**
 * @brief init device controller registers.
 * @return On success will return 0, and others indicate fail.
 */
int usb_dc_init(uint8_t ucIsFromTask);

/**
 * @brief deinit device controller registers.
 * @return On success will return 0, and others indicate fail.
 */
int usb_dc_deinit(void);

/**
 * @brief Set USB device address
 *
 * @param[in] addr Device address
 *
 * @return On success will return 0, and others indicate fail.
 */
int usbd_set_address(const uint8_t addr);

/**
 * @brief Get USB device speed
 *
 * @param[in] port port index
 *
 * @return port speed, USB_SPEED_LOW or USB_SPEED_FULL or USB_SPEED_HIGH
 */
uint8_t usbd_get_port_speed(const uint8_t port);

/**
 * @brief configure and enable endpoint.
 *
 * @param [in]  ep_cfg Endpoint config.
 *
 * @return On success will return 0, and others indicate fail.
 */
int usbd_ep_open(const struct usbd_endpoint_cfg *ep_cfg);

/**
 * @brief Disable the selected endpoint
 *
 * @param[in] ep Endpoint address
 *
 * @return On success will return 0, and others indicate fail.
 */
int usb_dc_faulted(void);
void usbd_event_recovery_handler(int from_isr);
int usbd_ep_close(const uint8_t ep);

/**
 * @brief Set stall condition for the selected endpoint
 *
 * @param[in] ep Endpoint address
 *
 *
 * @return On success will return 0, and others indicate fail.
 */
int usbd_ep_set_stall(const uint8_t ep);

/**
 * @brief Clear stall condition for the selected endpoint
 *
 * @param[in] ep Endpoint address corresponding to the one
 *               listed in the device configuration table
 *
 * @return On success will return 0, and others indicate fail.
 */
int usbd_ep_clear_stall(const uint8_t ep);

/**
 * @brief Check if the selected endpoint is stalled
 *
 * @param[in]  ep       Endpoint address
 *
 * @param[out] stalled  Endpoint stall status
 *
 * @return On success will return 0, and others indicate fail.
 */
 int usbd_ep_is_stalled(struct dwc2_udc *InstancePtr ,const uint8_t ep, uint8_t dir);

/**
 * @brief Setup in ep transfer setting and start transfer.
 *
 * This function is asynchronous.
 * This function is similar to uart with tx dma.
 *
 * This function is called to write data to the specified endpoint. The
 * supplied usbd_endpoint_callback function will be called when data is transmitted
 * out.
 *
 * @param[in]  ep        Endpoint address corresponding to the one
 *                       listed in the device configuration table
 * @param[in]  data      Pointer to data to write
 * @param[in]  data_len  Length of the data requested to write. This may
 *                       be zero for a zero length status packet.
 * @return 0 on success, negative errno code on fail.
 */
int usbd_ep_start_write(const uint8_t ep, const uint8_t *data, uint32_t data_len);

/**
 * @brief Setup out ep transfer setting and start transfer.
 *
 * This function is asynchronous.
 * This function is similar to uart with rx dma.
 *
 * This function is called to read data to the specified endpoint. The
 * supplied usbd_endpoint_callback function will be called when data is received
 * in.
 *
 * @param[in]  ep        Endpoint address corresponding to the one
 *                       listed in the device configuration table
 * @param[in]  data      Pointer to data to read
 * @param[in]  data_len  Max length of the data requested to read.
 *
 * @return 0 on success, negative errno code on fail.
 */
int usbd_ep_start_read(const uint8_t ep, uint8_t *data, uint32_t data_len);

/*
 * SG (descriptor) DMA: append one buffer to the endpoint's descriptor list.
 * With urb->last_flag == 0 the list is only extended; the call carrying
 * last_flag == 1 programs DIEPDMA and enables the endpoint.
 */
int usbd_ep_start_write_sg(const uint8_t ep, usb_request_cb *urb);
int usbd_ep_start_read_sg(const uint8_t ep, usb_request_cb *urb);

/*
 * Drop a partially built SG write list.  Only valid while the endpoint is
 * disabled (i.e. before the last_flag == 1 append succeeded).
 */
void usbd_ep_abort_write_sg(const uint8_t ep);

/* Debug helper: print one endpoint's SG registers and tracked descriptors.
 * Task context only. */
void usbd_ep_sg_dump(const char *tag, const uint8_t ep, const uint8_t dir);

/* usb dcd irq callback */

/**
 * @brief Usb connect irq callback.
 */
void usbd_event_connect_handler(void);

/**
 * @brief Usb disconnect irq callback.
 */
void usbd_event_disconnect_handler(void);

/**
 * @brief Usb resume irq callback.
 */
void usbd_event_resume_handler(void);

/**
 * @brief Usb suspend irq callback.
 */
void usbd_event_suspend_handler(void);

/**
 * @brief Usb reset irq callback.
 */
void usbd_event_reset_handler(void);

void USBD_IRQHandler(void);
void * getUsbd_config();
void usbd_rst_disconnect();
void usbd_rst_connect();
void usbd_unplug_reconnect(void);
void usbd_reconnect(void);
int usbd_ep_status(const uint8_t ep);
void USBD_IRQHandler_IPC_Kick_Handler(void);
void usbd_link_connect(uint32_t isInIsr);
void usbd_link_disconnect(uint32_t isInIsr);
void usbd_link_isr_handle(void);
void usbdResetIntrHandler(struct Usb_DevData *usbdInstance);
void usbd_send_msg_to_admin(uint32_t ulEvent);
void dwc2_ep0_start_read_setup(uint8_t *psetup);
void usbd_event_handler(uint8_t event);

/* Controller state shared with the port layer (port/ca7/port_ca7.c). */
extern struct dwc2_udc g_dwc2_udc;
extern SetupPacket setupPacket;
extern SetupPacket setupPacket0;
extern volatile uint32_t g_usb_stop_timeout[4];

/* Platform-neutral building blocks used by the port layer to implement
 * board-specific reset / cable policies.  No OS or SoC header is involved. */
void usbd_core_out_ep_transc(uint8_t ep_idx);
void usbd_core_in_ep_transc(uint8_t ep_idx);
void usbd_core_intr_mask_all(void);
void usbd_core_link_disable(void);
void usbd_core_link_enable(void);
void usbd_core_ep_reset_all(void);
void usbd_core_reset_dbg_block(void);
void usbd_core_reset_service(uint32_t doepmsk, uint32_t diepmsk);
int  usb_dc_notify_link_result(int success);
void usb_dc_low_level_init(void);
void usb_dc_low_level_deinit(void);
void usbd_vote_per1_sleep(uint8_t ucEnableSleep);
void usbd_vote_per1_sleep_for_ps(void);
int  usb_is_plugstate(void);





#ifdef __cplusplus
}
#endif


/*lint -restore*/


#endif /* USB_DC_H */
