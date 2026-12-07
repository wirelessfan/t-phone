/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : AtcTafDevIf.h
Description : device related request and response parameter definition.
History:
***************************************************************************/

#ifndef _ATCTAF_DEVIF_H_
#define _ATCTAF_DEVIF_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "AtcTafComm.h"


/*--------------------------------------------
---------------------------------------------*/
/* D_AT_EVENT_CGMI         AT+CGMI */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CGMI_PARAMETER;

/* D_AT_EVENT_CGMI_CNF     AT+CGMI */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucManufacturerLen;
    UCHAR                                           Manufacturer[D_ATC_CNF_STR_MAX];
}ST_ATC_CGMI_CNF_PARAMETER;

/* D_AT_EVENT_CGMI_T         AT+CGMI=? */
//TBD;

/* D_AT_EVENT_CGMI_T_CNF     AT+CGMI=? */
//TBD;

/* D_AT_EVENT_CGSN         AT+CGSN=<snt> */
typedef enum
{
    D_ATC_TAF_CGSN_TYPE_SN                          = 0,
    D_ATC_TAF_CGSN_TYPE_IMEI,
    D_ATC_TAF_CGSN_TYPE_IMEISV,
    D_ATC_TAF_CGSN_TYPE_SVN
}TAF_AT_CGSN_SNT_VALUE;
typedef UCHAR TAF_AT_CGSN_SNT_ENUM;

typedef struct
{
    TAF_AT_CGSN_SNT_ENUM                            ucSnt;
}ST_ATC_CGSN_PARAMETER;

/* D_AT_EVENT_CGSN_CNF     AT+CGSN=<snt> */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    TAF_AT_CGSN_SNT_ENUM                            ucSnt;
    UCHAR                                           ucLen;
    UCHAR                                           aucValue[D_ATC_CNF_STR_MAX];
}ST_ATC_CGSN_CNF_PARAMETER;

/* D_AT_EVENT_CGSN_T         AT+CGSN=? */
//TBD;

/* D_AT_EVENT_CGSN_T_CNF     AT+CGSN=? */
//TBD;

/* D_AT_EVENT_CGMR         AT+CGMR */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CGMR_PARAMETER;

/* D_AT_EVENT_CGMR_CNF     AT+CGMR */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucModuleVerLen;
    UCHAR                                           ModuleVer[D_ATC_CNF_STR_MAX];
}ST_ATC_CGMR_CNF_PARAMETER;

/* D_AT_EVENT_CGMR_T         AT+CGMR=? */
//TBD;

/* D_AT_EVENT_CGMR_T_CNF     AT+CGMR=? */
//TBD;

/* D_AT_EVENT_CGMM           AT+CGMM */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CGMM_PARAMETER;

/* D_AT_EVENT_CGMM_CNF       AT+CGMM */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucModelLen;
    UCHAR                                           ModelId[D_ATC_CNF_STR_MAX];
}ST_ATC_CGMM_CNF_PARAMETER;

/* D_AT_EVENT_CGMM_T         AT+CGMM=? */
//TBD;

/* D_AT_EVENT_CGMM_T_CNF     AT+CGMM=? */
//TBD;

/* D_AT_EVENT_SGSW           AT+SGSW */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_SGSW_PARAMETER;

/* D_AT_EVENT_SGSW_CNF       AT+SGSW */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucSoftVerLen;
    UCHAR                                           SoftVer[D_ATC_CNF_STR_MAX];
}ST_ATC_SGSW_CNF_PARAMETER;

/* D_AT_EVENT_SFHW           AT+SFHW */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_SFHW_PARAMETER;

/* D_AT_EVENT_SFHW_CNF       AT+SFHW */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucHwVerLen;
    UCHAR                                           HwVer[D_ATC_CNF_STR_MAX];
}ST_ATC_SFHW_CNF_PARAMETER;

/* D_AT_EVENT_I             ATI */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_ATI_PARAMETER;

/* D_AT_EVENT_I_CNF         ATI */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucManufacturerLen;
    UCHAR                                           Manufacturer[D_ATC_CNF_STR_MAX];
    UCHAR                                           ucModelIdLen;
    UCHAR                                           ModelId[D_ATC_CNF_STR_MAX];
    UCHAR                                           ucRevisionLen;
    UCHAR                                           Revision[D_ATC_CNF_STR_MAX];
    UCHAR                                           ucIMEILen;
    UCHAR                                           IMEI[D_ATC_CNF_STR_MAX];
}ST_ATC_I_CNF_PARAMETER;

/* D_AT_EVENT_LCTSN             AT+LCTSN */
#define D_ATC_P_LCTSN_VALUE_MAX                     100
typedef struct
{
    UCHAR                                           ucCmd;/* 0: read command, 1: write command */
    UCHAR                                           ucType; /* 7:IMEI; 8:IMEISN */
    UCHAR                                           ucValueLen;
    UCHAR                                           aucValue[D_ATC_P_LCTSN_VALUE_MAX];
}ST_ATC_LCTSN_PARAMETER;

/* D_AT_EVENT_LCTSN_CNF       AT+LCTSN */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucCmd;/* 0: read command, 1: write command */
    UCHAR                                           ucType; /* 7:IMEI; 8:IMEISN */
    UCHAR                                           ucLen;
    UCHAR                                           aucValue[D_ATC_CNF_STR_MAX];
}ST_ATC_LCTSN_CNF_PARAMETER;

/* D_AT_EVENT_LCTSN_T              AT+LCTSN=? */
//TBD;

/* D_AT_EVENT_LCTSN_T_CNF          AT+LCTSN=? TBD*/
//TBD;

/* D_AT_EVENT_CVERSION             AT+CVERSION */
typedef struct
{
    UCHAR                                           ucVerType;
}ST_ATC_CVERSION_PARAMETER;

/* D_AT_EVENT_CVERSION_CNF         AT+CVERSION */
typedef struct
{
    UCHAR                                           ucResult; /* 0: OK  1: ERROR */
    USHORT                                          usCause; 
    UCHAR                                           ucVerType;
    UCHAR                                           ucVerLen;
    UCHAR                                           Version[D_ATC_CNF_STR_MAX];
}ST_ATC_CVERSION_CNF_PARAMETER;

#ifdef __cplusplus
}
#endif

#endif


