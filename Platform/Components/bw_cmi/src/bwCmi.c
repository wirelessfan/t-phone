/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bwCmi.c
Description : bw command interface and msg process functions.
History:
***************************************************************************/

#include "user_entry.h"
#include "t4mod_product.h"
#include "board_config.h"
#include "u560_mod.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "timers.h"
#include "u560_5gnet.h"
#include "u560_vserial.h"
#include "bwCmi.h"
#include "bwCmiExt.h"
#include "basic_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if ENABLE_U560_CONTROL_PLANE

BW_CMI_CTX_STRU	g_bwCmi = {0};


static void prvCmiSendTask( void * pvArg )
{
    ( void ) pvArg;
	BW_CMI_SEND_MSG_STRU	stSendMsg = {0};

    for( ;; )
    {
    	if(0 != beCmiSendDequeue(&stSendMsg) || NULL == stSendMsg.pMsg || 0 == stSendMsg.ulLen)
		{
			continue;
		}

		if(BW_CMI_SEND_MSG_TAG == stSendMsg.ulTag)
		{
			
			u560_vserial_write(U560_VSERIAL_LINE_AT, stSendMsg.pMsg, stSendMsg.ulLen, 0);		//use vserial temp

			CMI_FREE(stSendMsg.pMsg);
		}
    }
}

static void prvCmiRecvTask( void * pvArg )
{
    uint8_t rxbuf[512];
    uint32_t wait_ms = 100U;

    ( void ) pvArg;

    for( ;; )
    {
        u560_vserial_read(U560_VSERIAL_LINE_AT, rxbuf, sizeof(rxbuf), wait_ms);
    }
}

int bwCmiInit(void)
{
	memset(&g_bwCmi, 0, sizeof(BW_CMI_CTX_STRU));

	g_bwCmi.sendQ = xQueueCreate(BW_CMI_SEND_Q_NUM, sizeof(BW_CMI_SEND_MSG_STRU));
	g_bwCmi.recvQ = xQueueCreate(BW_CMI_RECV_Q_NUM, sizeof(BW_CMI_RECV_MSG_STRU));

	if( xTaskCreate( prvCmiSendTask, "cmi-send", 4096U / sizeof( StackType_t ), NULL, 3U, NULL ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start cmi send task" );

		return 1;
    }

	if( xTaskCreate( prvCmiRecvTask, "cmi-recv", 4096U / sizeof( StackType_t ), NULL, 3U, NULL ) != pdPASS )
    {
        u560_log_printf( U560_LOG_MODEM, U560_LOG_ERROR, "Cannot start cmi recv task" );

		return 1;
    }

	return 0;
}

BW_CMI_SEND_RST_ENUM beCmiSendEnqueue(void *pstCmdFrame, UINT32 ulCmdFrameLen)
{
	BW_CMI_SEND_MSG_STRU 	stMsg 			= {0};

	stMsg.ulTag	= BW_CMI_SEND_MSG_TAG;
	stMsg.ulLen	= ulCmdFrameLen;
	stMsg.pMsg 	= pstCmdFrame;

	if(xQueueSend(g_bwCmi.sendQ, &stMsg, portMAX_DELAY) != pdPASS)
    {
        return BW_CMI_SEND_FAILED;
    }
	else
	{
		return BW_CMI_SEND_SUCCESS;
	}
}

int beCmiSendDequeue(BW_CMI_SEND_MSG_STRU *pstMsg)
{
	if(xQueueReceive(g_bwCmi.sendQ, pstMsg, 0U) != pdPASS)
	{
		return 1;
	}
	else
	{
		return 0;
	}
}

BW_CMI_SEND_RST_ENUM bwCmiReq(UINT32 usr_id, UINT32 msg_id, UCHAR *msg_ptr, UINT32 msg_len)
{
	UINT32					ulCmdLen 		= 0;
	UINT32					ulCmdFrameLen	= 0;
	BW_CMI_FRAME_STRU		*pstCmdFrame	= NULL;
	
	ulCmdLen = msg_len + BW_CMD_HEADER_SIZE;

	ulCmdFrameLen = ulCmdLen + BW_CMD_FRAME_HEADER_SIZE;

	CMI_MALLOC(pstCmdFrame, ulCmdFrameLen);

	pstCmdFrame->ulTag	= BW_CMI_MAGIC_NUM;
	pstCmdFrame->ulLen	= ulCmdLen;

	pstCmdFrame->stCmd.ulUsrId	= usr_id;
	pstCmdFrame->stCmd.ulMsgId	= msg_id;
	pstCmdFrame->stCmd.ulMsgLen	= msg_len;

	io_printf("[bwCmi] [bwCmiReq] usr_id: %d, msg_id: %d, msg_len: %d", usr_id, msg_id, msg_len);

	memcpy(pstCmdFrame->stCmd.aucMsg, msg_ptr, msg_len);

	return beCmiSendEnqueue(pstCmdFrame, ulCmdFrameLen);
}

#endif
