/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : AtcTafSmsIf.h
Description : sms related request and response parameter definition.
History:
***************************************************************************/
#ifndef _ATCTAF_SMSIF_H_
#define _ATCTAF_SMSIF_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "AtcTafComm.h"

/*D_AT_EVENT_CSMS       AT+CSMS*/
typedef ST_ATC_CMD_PARAMETER T_ATC_CSMS_PARAMETER;

/*D_AT_EVENT_CSMS_CNF           TBD*/


/*D_AT_EVENT_CPMS       AT+CPMS*/
typedef struct
{
    UCHAR                                           ucMem1;
    UCHAR                                           ucMem2Flag;
    UCHAR                                           ucMem2;
    UCHAR                                           ucMem3Flag;
    UCHAR                                           ucMem3;
}ST_ATC_CPMS_PARAMETER;
/*D_AT_EVENT_CPMS_CNF           TBD*/


/*D_AT_EVENT_CMGF       AT+CMGF*/
typedef ST_ATC_CMD_PARAMETER T_ATC_CMGF_PARAMETER;

/*D_AT_EVENT_CMGF_CNF           TBD*/


/*D_AT_EVENT_CSCA       AT+CSCA*/
#define D_ATC_P_CSCA_IND_SCA_SIZE_MAX               22
typedef struct
{
    UCHAR                                           ucIndScaLen;
    UCHAR                                           aucIndScaData[D_ATC_P_CSCA_IND_SCA_SIZE_MAX];
    UCHAR                                           ucToscaFlag;
    UCHAR                                           ucTosca;
}ST_ATC_CSCA_PARAMETER;

/*D_AT_EVENT_CSCA_CNF       TBD*/


/*D_AT_EVENT_CNMI       AT+CNMI*/
typedef struct
{
    UCHAR                                           ucMode;
    UCHAR                                           ucMt;
    UCHAR                                           ucBm;
    UCHAR                                           ucDs;
    UCHAR                                           ucBfr;
}ST_ATC_CNMI_PARAMETER;

/*D_AT_EVENT_CNMI_CNF       TBD*/


/*D_AT_EVENT_CMGL       AT+CMGL*/
typedef struct
{
    UCHAR                                           ucStatFlg;
    UCHAR                                           ucStat;
}ST_ATC_CMGL_PARAMETER;

/*D_AT_EVENT_CMGL_CNF       TBD*/

/*D_AT_EVENT_CMGR       AT+CMGR*/
typedef struct
{
    USHORT                                          usIndex;
}ST_ATC_CMGR_PARAMETER;

/*D_AT_EVENT_CMGR_CNF       TBD*/


/* D_AT_EVENT_CMGS      AT+CMGS
   D_AT_EVENT_CMGW      AT+CMGW*/

typedef enum
{
    ATC_TAF_CNMA_TEXT_MODE_SEND_RP_ACK              = 0,
    ATC_TAF_CNMA_PDU_MODE_SEND_RP_ACK,
    ATC_TAF_CNMA_PDU_MODE_SEND_RP_ERROR
}TAF_AT_CNMA_NUM_VALUE;
typedef UCHAR TAF_AT_CNMA_ENUM;

#define D_ATC_P_PDU_SIZE_MAX                        176                                 /* Pdu length                           */
#define D_ATC_P_TPDU_SIZE_MIN                       7                                   /* Tpdu length                          */
#define D_ATC_P_TPDU_SIZE_MAX                       164                                 /* Tpdu length                          */

typedef struct
{
    UCHAR                                           ucSmsMode;
    UCHAR                                           ucStat;                             /* CMGW                                 */
    TAF_AT_CNMA_ENUM                                ucNum;                              /* CNMA                                 */
    UCHAR                                           ucPduFlg;
    UCHAR                                           ucPduLength;
    UCHAR                                           aucPduData[D_ATC_P_PDU_SIZE_MAX];
    UCHAR                                           ucTPduFlg;
    UCHAR                                           ucTpduLength;
    UCHAR                                           aucTpduData[D_ATC_P_TPDU_SIZE_MAX];
}ST_ATC_PDU_TPDU_PARAMETER;


/*D_AT_EVENT_CMGS_CNF       TBD*/
/*D_AT_EVENT_CMGW_CNF       TBD*/


/*D_AT_EVENT_CMGD       AT+CMGD*/
typedef struct
{
    USHORT                                          usIndex;
    UCHAR                                           ucDelFlagFlg;
    UCHAR                                           ucDelFlag;
}ST_ATC_CMGD_PARAMETER;

/*D_AT_EVENT_CMGD_CNF       TBD*/


/*D_AT_EVENT_CMMS       AT+CMMS*/
typedef ST_ATC_CMD_PARAMETER T_ATC_CMMS_PARAMETER;

/*D_AT_EVENT_CMMS_CNF       TBD*/

/*D_AT_EVENT_CMSS       AT+CMSS*/
typedef struct
{
    USHORT                                          usIndex;
}ST_ATC_CMSS_PARAMETER;

/*D_AT_EVENT_CMSS_CNF       TBD*/


/*D_AT_EVENT_C5GUSMS    AT+C5GUSMS*/
typedef struct
{
    UCHAR                                           ucMode;
    UCHAR                                           ucSmsReq;
}ST_ATC_C5GUSMS_PARAMETER;


/*D_AT_EVENT_C5GUSMS_CNF       TBD*/


#ifdef __cplusplus
}
#endif

#endif


