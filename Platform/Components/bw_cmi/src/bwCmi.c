/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bwCmi.c
Description : bw command interface and msg process functions.
History:
***************************************************************************/

#include "t4mod_product.h"
#include "board_config.h"
#include "bwCmi.h"
#include "bwCmiExt.h"
#include "bw_mdm_chan.h"
#include "basic_io.h"

#include <stddef.h>
#include <string.h>

#if ENABLE_U560_CONTROL_PLANE

_Static_assert(offsetof(BW_CMD_STRU, aucMsg) == BW_CMD_HEADER_SIZE,
               "BW_CMD_STRU payload offset must match BW_CMD_HEADER_SIZE");

static bw_cmi_rx_cb_t s_cmi_rx_cb;

static void prvCmiChanRxCb(const void *data, uint16_t len, uint32_t flags, void *user)
{
    const BW_CMD_STRU *pstCmd = (const BW_CMD_STRU *)data;

    (void)flags;
    (void)user;
    if (pstCmd == NULL || len < BW_CMD_HEADER_SIZE)
    {
        return;
    }
    if (pstCmd->ulMsgLen != (uint32_t)(len - BW_CMD_HEADER_SIZE))
    {
        return;
    }
    if (s_cmi_rx_cb != NULL)
    {
        s_cmi_rx_cb(pstCmd->ulUsrId,
                    pstCmd->ulMsgId,
                    pstCmd->aucMsg,
                    pstCmd->ulMsgLen);
    }
}

void bwCmiRegisterRxCb(bw_cmi_rx_cb_t cb)
{
    s_cmi_rx_cb = cb;
}

int bwCmiInit(void)
{
    return (bw_mdm_chan_register_rx(prvCmiChanRxCb, NULL) == MODEM_CTL_CHAN_OK) ? 0 : 1;
}

BW_CMI_SEND_RST_ENUM bwCmiReq(UINT32 usr_id, UINT32 msg_id, UCHAR *msg_ptr, UINT32 msg_len)
{
    mdmctrl_pool_desc_t desc;
    void               *buf = NULL;
    BW_CMD_STRU        *pstCmd;

    if (msg_id > 0xffffu || msg_len > (MODEM_CTL_POOL_MAX_LEN - BW_CMD_HEADER_SIZE) ||
        (msg_len > 0u && msg_ptr == NULL))
    {
        return BW_CMI_SEND_FAILED;
    }

    if (bw_mdm_chan_alloc((uint16_t)(BW_CMD_HEADER_SIZE + msg_len), &desc, &buf) != MODEM_CTL_CHAN_OK)
    {
        return BW_CMI_SEND_FAILED;
    }

    pstCmd = (BW_CMD_STRU *)buf;
    pstCmd->ulUsrId  = usr_id;
    pstCmd->ulMsgId  = msg_id;
    pstCmd->ulMsgLen = msg_len;
    if (msg_len > 0u)
    {
        memcpy(pstCmd->aucMsg, msg_ptr, msg_len);
    }

    if (bw_mdm_chan_send_desc(&desc) != MODEM_CTL_CHAN_OK)
    {
        return BW_CMI_SEND_FAILED;
    }

    return BW_CMI_SEND_SUCCESS;
}

#endif
