/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : bwCmiExt.h
Description : header file for bw extern api.
History:
***************************************************************************/

#ifndef _BW_CMI_EXT_H__
#define _BW_CMI_EXT_H__

typedef enum
{
	BW_CMI_SEND_SUCCESS			= 0,
	BW_CMI_SEND_FAILED			= 1
}BW_CMI_SEND_RST_ENUM;

extern BW_CMI_SEND_RST_ENUM bwCmiReq(UINT32 usr_id, UINT32 msg_id, UCHAR *msg_ptr, UINT32 msg_len);

#endif
