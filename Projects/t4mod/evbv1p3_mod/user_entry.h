/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : user_entry.h
Description : Reference application startup and cellular connection management.
History:
***************************************************************************/

#ifndef T4MOD_EVBV1P3_MOD_USER_ENTRY_H
#define T4MOD_EVBV1P3_MOD_USER_ENTRY_H

typedef unsigned char         UCHAR;
typedef unsigned int          UINT32;

typedef struct
{
    int                         cmdId;
    void                        (*funcCall)(UCHAR *msg_ptr, UINT32 msg_len);
}AtCallBackFuncTable;


void t4mod_product_user_entry(void);

#endif
