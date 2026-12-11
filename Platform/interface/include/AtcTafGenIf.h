/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : AtcTafGenIf.h
Description : general related request and response parameter definition.
History:
***************************************************************************/
#ifndef _ATCTAF_GENIF_H_
#define _ATCTAF_GENIF_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "AtcTafComm.h"


/*--------------------------------------------
---------------------------------------------*/

/* D_AT_EVENT_CFUN     AT+CFUN  */
typedef struct
{
    UCHAR                                           ucFun;
    UCHAR                                           ucRst;
}ST_ATC_CFUN_PARAMETER;

/* D_AT_EVENT_CFUN_CNF  */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CFUN_CNF_PARAMETER;

/* D_AT_EVENT_CFUN_R     AT+CFUN?  */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CFUN_R_PARAMETER;

/* D_AT_EVENT_CFUN_R_CNF  */
typedef struct
{
    UCHAR                                           ucValue;
    USHORT                                          usCause;
    UCHAR                                           ucResult;
}ST_ATC_CFUN_R_CNF_PARAMETER;

/* D_AT_EVENT_CFUN_T     AT+CFUN=?  */
//TBD

/* D_AT_EVENT_CFUN_T_CNF  */
//TBD



/* D_AT_EVENT_ASSERT     AT+ASSERT */
typedef struct
{
    UCHAR                                           ucMode;
}ST_ATC_ASSERT_PARAMETER;



/* D_AT_EVENT_CSUPI      AT+CSUPI */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CSUPI_PARAMETER;

/* D_AT_EVENT_CSUPI_CNF  */
typedef struct
{
    UCHAR                                           ucValue;
    USHORT                                          usCause;
    UCHAR                                           ucLen;
    UCHAR                                           aucResult[D_ATC_CNF_STR_MAX];
}ST_ATC_CSUPI_CNF_PARAMETER;

/* D_AT_EVENT_CSUPI_T     AT+CSUPI=?  */
//TBD

/* D_AT_EVENT_CSUPI_T_CNF  */
//TBD



/* D_AT_EVENT_V           ATV */
typedef ST_ATC_CMD_PARAMETER ST_ATC_V_PARAMETER;

/* D_AT_EVENT_V_CNF  */
typedef ST_ATC_RSP_PARAMETER ST_ATC_V_CNF_PARAMETER;



/* D_AT_EVENT_F           AT&F */
typedef ST_ATC_CMD_PARAMETER ST_ATC_F_PARAMETER;

/* D_AT_EVENT_F_CNF  */
typedef ST_ATC_RSP_PARAMETER ST_ATC_F_CNF_PARAMETER;



/* D_AT_EVENT_CMEE        AT+CMEE */
typedef ST_ATC_CMD_PARAMETER ST_ATC_CMEE_PARAMETER;

/* D_AT_EVENT_CMEE_CNF  */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CMEE_CNF_PARAMETER;

/* D_AT_EVENT_CMEE_R     AT+CMEE?  */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CMEE_R_PARAMETER;

/* D_AT_EVENT_CMEE_R_CNF  */
typedef struct
{
    UCHAR                                           ucValue;
    USHORT                                          usCause;
    UCHAR                                           ucResult;
}ST_ATC_CMEE_R_CNF_PARAMETER;

/* D_AT_EVENT_CMEE_T     AT+CMEE=?  */
//TBD

/* D_AT_EVENT_CMEE_T_CNF  */
//TBD



/* D_AT_EVENT_CLAC         AT+CLAC */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CLAC_PARAMETER;

/* D_AT_EVENT_CLAC_CNF  */
#if 0
Note: donot support this cmd sofar, because the size of cnf msg is large
#define D_ATC_CNF_CLAC_ATNUM_MAX                           300
typedef struct
{
    UCHAR                                           ucValue;
    USHORT                                          usCause;
    USHORT                                          usCmdNum;
    UCHAR                                           ucCmd[D_ATC_CNF_CLAC_ATNUM_MAX][D_ATC_CNF_STR_MAX];
}ST_ATC_CLAC_CNF_PARAMETER;
#endif

/* D_AT_EVENT_CLAC_T     AT+CMEE=?  */
//TBD

/* D_AT_EVENT_CLAC_T_CNF  */
//TBD



/* D_AT_EVENT_RESET      AT+RESET */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_RESET_PARAMETER;



/* D_AT_EVENT_USBINFO    AT^USBINFO */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_USBINFO_PARAMETER;

/* D_AT_EVENT_USBINFO_CNF    */
typedef struct
{
    UCHAR                                           ucValue;
    USHORT                                          usVid;
    USHORT                                          usPid;
    UCHAR                                           ucEndPointName[3][D_ATC_CNF_STR_MAX];/* 0:port_name_1; 1:port_name_2; 2:port_name_3 */
}ST_ATC_USBINFO_CNF_PARAMETER;

#ifdef __cplusplus
}
#endif

#endif

