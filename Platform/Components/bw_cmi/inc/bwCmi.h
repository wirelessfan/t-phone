/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bwCmi.h
Description : header file for bw api.
History:
***************************************************************************/

#ifndef _BW_CMI_H__
#define _BW_CMI_H__

#include "FreeRTOS.h"
#include "queue.h"
#include "AtcTafComm.h"
#include "bwCmiExt.h"

#include <stdlib.h>
#include <string.h>

#define BW_CMD_HEADER_SIZE			12
#define BW_CMD_FRAME_HEADER_SIZE	8

#define BW_CMI_SEND_Q_NUM			10
#define BW_CMI_RECV_Q_NUM			10

#define BW_CMI_SEND_MSG_TAG			0x494E5445

#define BW_CMI_MAGIC_NUM			0x4257434D

#define	CMI_MALLOC(ptr, size)	\
do {							\
	ptr = malloc(size);			\
	memset(ptr, 0, size);		\
} while (0)

#define CMI_FREE(ptr)			\
do {							\
	free(ptr);					\
	ptr = NULL;					\
} while (0)


typedef struct
{
	UINT32 			ulUsrId;
	UINT32			ulMsgId;
	UINT32			ulMsgLen;
	UCHAR			aucMsg[1];
}BW_CMD_STRU;

typedef struct
{
	uint32_t 		ulTag;
	uint32_t		ulLen;
	BW_CMD_STRU		stCmd;
}BW_CMI_FRAME_STRU;

typedef struct
{
	QueueHandle_t	sendQ;
	QueueHandle_t	recvQ;
}BW_CMI_CTX_STRU;

typedef struct
{
	UINT32			ulTag;
	UINT32			ulLen;
	void			*pMsg;
}BW_CMI_SEND_MSG_STRU;

typedef struct
{
	uint32_t		ulTag;
	void			*pMsg;
}BW_CMI_RECV_MSG_STRU;


int bwCmiInit(void);
int beCmiSendDequeue(BW_CMI_SEND_MSG_STRU *pstMsg);

#endif
