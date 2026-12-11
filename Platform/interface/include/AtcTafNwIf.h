/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : AtcTafNwIf.h
Description : network related request and response parameter definition.
History:
***************************************************************************/

#ifndef _ATCTAF_NWIF_H_
#define _ATCTAF_NWIF_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "AtcTafComm.h"


/*--------------------------------------------
---------------------------------------------*/
/* D_AT_EVENT_C5GREG    AT+C5GREG */
typedef struct
{
    UCHAR                                           ucN;
}ST_ATC_C5GREG_PARAMETER;

/* D_AT_EVENT_C5GREG_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_C5GREG_CNF_PARAMETER;

/* D_AT_EVENT_C5GREG_R    AT+C5GREG */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_C5GREG_R_PARAMETER;

/* D_AT_EVENT_C5GREG_R_CNF */
typedef enum
{
    D_AT_SST_PRESENT                                = 1,                    /* slice/service type (SST) is present      */
    D_AT_SD_PRESENT                                 = 2,                    /* slice differentiator (SD) are present    */
    D_AT_MAP_SST_PRESENT                            = 4,                    /* mapped configured SST are present        */
    D_AT_MAP_SD_PRESENT                             = 8                     /* mapped configured SD are present         */
}TAF_AT_SNSSA_INFO_FLAG_VALUE;
typedef UCHAR TAF_AT_SNSSA_INFO_FLAG_ENUM;

#define D_AT_SNSSAI_SD_LENGTH                       3

typedef struct
{
    TAF_AT_SNSSA_INFO_FLAG_ENUM                     ucSnssaiFlg;
    UCHAR                                           ucSst;
    UCHAR                                           aucSd[D_AT_SNSSAI_SD_LENGTH];
    UCHAR                                           ucMapSst;
    UCHAR                                           aucMapSd[D_AT_SNSSAI_SD_LENGTH];
} ST_ATC_SNSSA_INFO_STRU;

typedef struct
{
#define D_AT_5GREG_STATUS_NOT_REGISTERED            0
#define D_AT_5GREG_STATUS_REG_HPLMN                 1
#define D_AT_5GREG_STATUS_REGINI_OR_SEARCH          2
#define D_AT_5GREG_STATUS_REG_DENIED                3
#define D_AT_5GREG_STATUS_UNKNOWN                   4
#define D_AT_5GREG_STATUS_REG_ROAMING               5
#define D_AT_5GREG_STATUS_REG_EMERG_ONLY            8
    UCHAR                                           uc5gRegStat;                    /* indicates the NR registration status */
    UCHAR                                           ucCellInfoFlg;
    UCHAR                                           ucRejectCauseFlg;
    UINT32                                          ulTac;                          /* tracking area code                   */
    UCHAR                                           aucCi[5];                       /* five byte NR cell ID                 */

    UCHAR                                           ucCnt;                          /* the number of allowed S-NSSAIs received from the network */
#define D_AT_MAX_ALLOW_SNSSAI_NUM                   8                               /* 24501:9.11.3.37 The number of S-NSSAI values in a requested NSSAI or allowed NSSAI cannot exceed eight */
    ST_ATC_SNSSA_INFO_STRU                          aSnssai[D_AT_MAX_ALLOW_SNSSAI_NUM];

#define D_AT_5GREG_MM_CAUSE                         0
#define D_AT_5GREG_SPEC_CAUSE                       1
    UCHAR                                           ucCauseType;                    /* indicates the type of <reject_cause> */
    UCHAR                                           ucRejectCause;                  /*  contains the cause of the failed registration. */
}ST_ATC_C5GREG_COMMON_PARAMETER;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucN;

    ST_ATC_C5GREG_COMMON_PARAMETER                  stCommPara;
}ST_ATC_C5GREG_R_CNF_PARAMETER;

/* D_AT_EVENT_C5GREG_IND */
typedef struct
{
    ST_ATC_C5GREG_COMMON_PARAMETER                  stCommPara;
}ST_ATC_C5GREG_IND_PARAMETER;


/* D_AT_EVENT_COPS    AT+COPS */
typedef enum
{
    D_ATC_TAF_COPS_MODE_AUTO                        = 0,
    D_ATC_TAF_COPS_MODE_MANUAL,
    D_ATC_TAF_COPS_MODE_DEREG,
    D_ATC_TAF_COPS_MODE_SET_FORMAT_ONLY,
    D_ATC_TAF_COPS_MODE_MANUAL_AUTO
}TAF_AT_COPS_MODE_VALUE;
typedef UCHAR TAF_AT_COPS_MODE_ENUM;

typedef struct
{
    TAF_AT_COPS_MODE_ENUM                           ucMode;
    UCHAR                                           ucFormatFlag;
    UCHAR                                           ucFormat;
    UCHAR                                           ucPerFlag;
    UCHAR                                           aucPer[3];
    UCHAR                                           ucActFlg;
    UCHAR                                           ucAct;
}ST_ATC_COPS_PARAMETER;

/* D_AT_EVENT_COPS_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_COPS_CNF_PARAMETER;

/* D_AT_EVENT_COPS_R    AT+COPS */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_COPS_R_PARAMETER;

/* D_AT_EVENT_COPS_R_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucCopsFormat;
    TAF_AT_COPS_MODE_VALUE                          ucMode;
    UINT32                                          ulPlmnInfo;
    UCHAR                                           ucShortNetworkNameLen;
    UCHAR                                           ucShortNNCodingScheme;
    UCHAR                                           aucShortNetworkName[D_ATC_CNF_STR_MAX];
    UCHAR                                           ucFullNetworkNameLen;
    UCHAR                                           ucFullNNCodingScheme;
    UCHAR                                           aucFullNetworkName[D_ATC_CNF_STR_MAX];
} ST_ATC_COPS_R_CNF_PARAMETER;

/* D_AT_EVENT_COPS_T    AT+COPS */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_COPS_T_PARAMETER;

/* D_AT_EVENT_COPS_T_CNF */
typedef struct
{
#define D_AT_OPER_STA_UNKNOWN                       0
#define D_AT_OPER_STA_AVAILABLE                     1
#define D_AT_OPER_STA_REGISTER                      2
#define D_AT_OPER_STA_FORBIDDEN                     3
    UCHAR                                           ucState;
    UINT32                                          ulPlmnNum;                      /* MCC2+MCC1+MNC3+MCC3+MNC2+MNC1                */
    UCHAR                                           ucRat; /* 1: 5G, 4: LTE */
} TAF_AT_OPERATOR_INF_STRU;

typedef UCHAR TAF_AT_OPER_ERRCODE_ENUM;
typedef enum
{
    TAF_AT_OPE_ERROR_NULL                                    = 0,
    TAF_AT_OPE_ERROR_OPE_NOT_ALLOW                           = 3,
    TAF_AT_OPE_ERROR_NOT_FOUND                               = 22
}TAF_AT_OPER_ERRCODE_VALUE;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    TAF_AT_OPER_ERRCODE_ENUM                        ucErrCode; /* when ucOpeInfCnt is 0,ucErrCode is valid     */

#define D_AT_OPER_INFO_MAX_NUM                      16
    UCHAR                                           ucCnt;
    TAF_AT_OPERATOR_INF_STRU                        aOpeInf[D_AT_OPER_INFO_MAX_NUM];
} ST_ATC_COPS_T_CNF_PARAMETER;


/* D_AT_EVENT_CESQ    AT+CESQ */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CESQ_PARAMETER;

/* D_AT_EVENT_CESQ_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucCurrentRat; /* 1: 5G, 4: LTE */
    UCHAR                                           ucSsRsrp;
    UCHAR                                           ucSsRsrq;
    UCHAR                                           ucSsSinr;
} ST_ATC_CESQ_CNF_PARAMETER;


/* D_AT_EVENT_CSCON    AT+CSCON */
typedef struct
{
    UCHAR                                           ucN;
}ST_ATC_CSCON_PARAMETER;

/* D_AT_EVENT_CSCON_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CSCON_CNF_PARAMETER;

/* D_AT_EVENT_CSCON_R    AT+CSCON */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CSCON_R_PARAMETER;

/* D_AT_EVENT_CSCON_R_CNF */
typedef struct
{
    UCHAR                                           ucMode; /* 0: IDLE, 1: CONNTECT */
    UCHAR                                           ucState; /* 7: LTE connected, 8: NR connected, 9: NR inactive */
    UCHAR                                           ucAccess; /* 3: LTE TDD cell, 4: LTE FDD cell, 5: NR cell */
    UCHAR                                           ucCoreNetwork; /* 0: EPC, 1: 5GC */
}ST_ATC_CSCON_COMMON_PARAMETER;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucN;

    ST_ATC_CSCON_COMMON_PARAMETER                   stCommPara;
}ST_ATC_CSCON_R_CNF_PARAMETER;

/* D_AT_EVENT_CSCON_IND */
typedef struct
{
    ST_ATC_CSCON_COMMON_PARAMETER                   stCommPara;
}ST_ATC_CSCON_IND_PARAMETER;


/* D_AT_EVENT_CCAGS    AT+CCAGS */
#define D_AT_MAX_CAG_MAX_HRNN_NUM                   49

typedef struct
{
    UCHAR                                           ucMode;
    UCHAR                                           ucFormatFlag;
    UCHAR                                           ucFormat;
    UCHAR                                           ucCagInfoFlag;
    UCHAR                                           aucPer[3];
    UINT32                                          ulCagId;
    UCHAR                                           ucHrnnLen;
    UCHAR                                           aucHrnn[D_AT_MAX_CAG_MAX_HRNN_NUM];
    UCHAR                                           ucActFlg;
    UCHAR                                           ucAct;
}ST_ATC_CCAGS_PARAMETER;

/* D_AT_EVENT_CCAGS_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CCAGS_CNF_PARAMETER;

/* D_AT_EVENT_CCAGS_R    AT+CCAGS */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CCAGS_R_PARAMETER;

/* D_AT_EVENT_CCAGS_R_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucCcagsFormat;
    TAF_AT_COPS_MODE_ENUM                           ucMode;
    UINT32                                          ulPlmnInfo;
    UINT32                                          ulCagId;
    UCHAR                                           bIsHrnnExist;
    UCHAR                                           aucHrnn[D_AT_MAX_CAG_MAX_HRNN_NUM];
} ST_ATC_CCAGS_R_CNF_PARAMETER;

/* D_AT_EVENT_CCAGS_T    AT+CCAGS */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CCAGS_T_PARAMETER;

/* D_AT_EVENT_CCAGS_T_CNF */
typedef struct
{
#define D_AT_CAG_OPER_STA_ALLOW_PLMN_MANUAL_SEL_CAG_ID               0
#define D_AT_CAG_OPER_STA_IN_ALLOW_CAG_LIST                          1
    UCHAR                                           ucState;
    UINT32                                          ulPlmnNum;                      /* MCC2+MCC1+MNC3+MCC3+MNC2+MNC1                */
    UINT32                                          ulCagId;
    UCHAR                                           bIsHrnnExist;
    UCHAR                                           aucHrnn[D_AT_MAX_CAG_MAX_HRNN_NUM];
    UCHAR                                           ucRat; /* 1: 5G, 4: LTE */
} TAF_AT_CAG_OPERATOR_STRU;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    TAF_AT_OPER_ERRCODE_ENUM                        ucErrCode; /* when ucOpeInfCnt is 0,ucErrCode is valid     */

#define D_AT_CAG_INFO_MAX_NUM                       10
    UCHAR                                           ucCnt;
    TAF_AT_CAG_OPERATOR_STRU                        astCagOpe[D_AT_CAG_INFO_MAX_NUM];
}ST_ATC_CCAGS_T_CNF_PARAMETER;


/* D_AT_EVENT_CRLADN    AT+CRLADN */
typedef struct
{
    unsigned char                                   ucDnnLen;
    unsigned char                                   aucDnn[NAS_SM_MAX_APN_LENGTH-1];
}ST_ATC_DNN_INFO_STRU;

typedef struct
{
    UCHAR                                           ucLadnDnnNum;
#define D_AT_LADN_DNN_LIST_MAS_NUM                  8
    ST_ATC_DNN_INFO_STRU                            astLadnDnnList[D_AT_LADN_DNN_LIST_MAS_NUM];
}ST_ATC_CRLADN_PARAMETER;

/* D_AT_EVENT_CRLADN_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CRLADN_CNF_PARAMETER;


/* D_AT_EVENT_CLADN    AT+CLADN */
typedef struct
{
    UCHAR                                           ucN;
}ST_ATC_CLADN_PARAMETER;

/* D_AT_EVENT_CLADN_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CLADN_CNF_PARAMETER;

/* D_AT_EVENT_CLADN_R    AT+CLADN */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CLADN_R_PARAMETER;

/* D_AT_EVENT_CLADN_R_CNF TBD */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;
} ST_ATC_CLADN_R_CNF_PARAMETER;

/* D_AT_EVENT_CLADN_IND TBD */


/* D_AT_EVENT_CMICO    AT+CMICO */
typedef struct
{
    UCHAR                                           ucN;
    UCHAR                                           ucMicoMode;
    UCHAR                                           ucT3324LenReq;
}ST_ATC_CMICO_PARAMETER;

/* D_AT_EVENT_CMICO_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CMICO_CNF_PARAMETER;

/* D_AT_EVENT_CMICO_R    AT+CMICO */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CMICO_R_PARAMETER;

/* D_AT_EVENT_CMICO_R_CNF*/
typedef UCHAR TAF_AT_MICO_MODE_ENUM;
typedef enum
{
    TAF_AT_NOT_USE_MICO_MODE,
    TAF_AT_USE_MICO_MODE
}TAF_AT_MICO_MODE_VALUE;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucN;

    TAF_AT_MICO_MODE_ENUM                           ucReqMicoMode;
    TAF_AT_MICO_MODE_ENUM                           ucCurMicoMode;

#define D_AT_MM_TA_NOT_ALL_PLMN                     0
#define D_AT_MM_TA_ALL_PLMN                         1
    UCHAR                                           ucRAAI;

#define D_AT_MM_SPR_TIMER_NOT_USED                  0
#define D_AT_MM_SPR_TIMER_USED                      1
    UCHAR                                           ucSPRT;

    UCHAR                                           ucT3324LenReq;
    UCHAR                                           ucT3324LenAlloc;
}ST_ATC_CMICO_R_CNF_PARAMETER;

/* D_AT_EVENT_CMICO_IND TBD */


/* D_AT_EVENT_CEDRXS    AT+CEDRXS */
typedef enum
{
    EDRX_MODE_DISABLE                               = 0,
    EDRX_MODE_ENABLE,
    EDRX_MODE_ENABLE_RETURN_NW_VALUE,
    EDRX_MODE_DISABLE_DISCARD
}TAF_AT_CEDRXS_MODE_VALUE;
typedef UCHAR TAF_AT_CEDRXS_MODE_ENUM;

typedef struct
{
    TAF_AT_CEDRXS_MODE_ENUM                         ucMode;
    UCHAR                                           ucActTypeFlg;
    UCHAR                                           ucActType;
    UCHAR                                           ucDrxValueFlag;
    UCHAR                                           ucDrxValReq;
}ST_ATC_CEDRXS_PARAMETER;

/* D_AT_EVENT_CEDRXS_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CEDRXS_CNF_PARAMETER;

/* D_AT_EVENT_CEDRXS_IND TBD */


/* D_AT_EVENT_CEDRXRDP    AT+CEDRXRDP */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CEDRXRDP_PARAMETER;

/* D_AT_EVENT_CEDRXRDP_CNF TBD */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CEDRXRDP_CNF_PARAMETER;


/* D_AT_EVENT_PLMN    AT^PLMN */
typedef struct
{
    UCHAR                                           ucPlmnRptFlg;
}ST_ATC_PLMN_PARAMETER;

/* D_AT_EVENT_PLMN_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_PLMN_CNF_PARAMETER;

/* D_AT_EVENT_PLMN_R    AT^PLMN */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_PLMN_R_PARAMETER;

/* D_AT_EVENT_PLMN_R_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucPlmnRptFlg;
    UINT32                                          ulCurrPlmnId; /* MCC2+MCC1+MNC3+MCC3+MNC2+MNC1                */
}ST_ATC_PLMN_R_CNF_PARAMETER;

/* D_AT_EVENT_PLMN_IND */
typedef struct
{
    UINT32                                          ulCurrPlmnId; /* MCC2+MCC1+MNC3+MCC3+MNC2+MNC1                */
}ST_ATC_PLMN_IND_PARAMETER;


/* D_AT_EVENT_REJINFO    AT^REJINFO */
typedef struct
{
    UCHAR                                           ucRejInfoRptFlg;
}ST_ATC_REJINFO_PARAMETER;

/* D_AT_EVENT_REJINFO_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_REJINFO_CNF_PARAMETER;

/* D_AT_EVENT_REJINFO_R    AT^REJINFO */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_REJINFO_R_PARAMETER;

/* D_AT_EVENT_REJINFO_R_CNF */
typedef struct
{
    UINT32                                          ulCurrPlmnId; /* MCC2+MCC1+MNC3+MCC3+MNC2+MNC1                */
    UCHAR                                           ucDomain; /*1: CS only; 2: PS only; 3: CS+PS;*/
    UCHAR                                           ucRejectCause; /* contains the cause of the failed registration. */
    UCHAR                                           ucRat; /* 1: 5G, 4: LTE */
    UCHAR                                           ucRejType; /* 0: registration reject; */
}ST_ATC_REJINFO_COMMON_PARAMETER;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucRejInfoRptFlg;

    ST_ATC_REJINFO_COMMON_PARAMETER                 stCommPara;
}ST_ATC_REJINFO_R_CNF_PARAMETER;

/* D_AT_EVENT_REJINFO_IND */
typedef struct
{
    ST_ATC_REJINFO_COMMON_PARAMETER                 stCommPara;
}ST_ATC_REJINFO_IND_PARAMETER;


/* D_AT_EVENT_SYSINFOEX    AT^SYSINFOEX */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_SYSINFOEX_PARAMETER;

/* D_AT_EVENT_SYSINFOEX_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    /* 0: no service; 1: limited service; 2: in service; 3: non-allowed service; 4: deep sleep*/
    UCHAR                                           ucSrvStatus;
    /* 0: no service; 1: CS service only; 2: PS service only; 3: CS+PS combined service; 4: camping cell but not registed yet;
     * 5: CS + VOLTE; 6: VOLTE only*/
    UCHAR                                           ucSrvDomain;
    /* 0: not roaming; 1: roaming; 2: unknown */
    UCHAR                                           ucRoamStatus;
    /* 0: sim invalid; 1: sim valid; 2: sim invalid for CS; 3: sim invalid for PS; 4: SIM invalid for CS/PS */
    UCHAR                                           ucSimStatus;
    /* 0: sim lock not enabled; 1: sim lock enabled */
    UCHAR                                           ucSimLockStatus;
    /* 9: LTE; 12: 5G */
    UCHAR                                           ucSysMode;
    /* 71: FDD LTE; 72: TDD LTE; 82: NR5G */
    UCHAR                                           ucSubMode;
}ST_ATC_SYSINFOEX_CNF_PARAMETER;


/* D_AT_EVENT_EONS    AT^EONS */
typedef struct
{
    UCHAR                                           ucMode; /*1-5*/
    UCHAR                                           ucPlmnIdFlag;
    UCHAR                                           aucPlmnId[3];
    UCHAR                                           ucPlmnLenFlg;
    UCHAR                                           ucPlmnLen;
}ST_ATC_EONS_PARAMETER;

/* D_AT_EVENT_EONS_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucMode;
    UINT32                                          ulPlmnInfo; /* MCC2+MCC1+MNC3+MCC3+MNC2+MNC1                */

    UCHAR                                           ucFullNetworkNameLen;
    UCHAR                                           aucFullNetworkName[D_ATC_CNF_STR_MAX];
    UCHAR                                           ucShortNetworkNameLen;
    UCHAR                                           aucShortNetworkName[D_ATC_CNF_STR_MAX];

    UCHAR                                           ucEfSpnExist;
    UCHAR                                           aucSpnCtn[17];
}ST_ATC_EONS_CNF_PARAMETER;


/* D_AT_EVENT_SYSCFGEX    AT^SYSCFGEX */
#define D_ATC_SYSCFGEX_MAX_LTE_BAND_NUM             2
#define D_ATC_SYSCFGEX_MAX_BAND_NUM                 8
typedef struct
{
    UCHAR                                           ucPreferedRatFlag;
    NAS_RAT_ENUM                                    ucPreferedRat;
    UCHAR                                           ucRoamFlag;
    UCHAR                                           ucRoamType;
    UCHAR                                           aucLteBandFlag[D_ATC_SYSCFGEX_MAX_LTE_BAND_NUM];
    UINT64                                          aullLteBandInfo[D_ATC_SYSCFGEX_MAX_LTE_BAND_NUM];
    UCHAR                                           aucBandFlag[D_ATC_SYSCFGEX_MAX_BAND_NUM];
    UINT64                                          aullBandInfo[D_ATC_SYSCFGEX_MAX_BAND_NUM];
    UCHAR                                           ucChangeDuration;
}ST_ATC_SYSCFGEX_PARAMETER;

/* D_AT_EVENT_SYSCFGEX_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_SYSCFGEX_CNF_PARAMETER;

/* D_AT_EVENT_SYSINFOEX_R    AT^SYSINFOEX */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_SYSINFOEX_R_PARAMETER;

/* D_AT_EVENT_SYSINFOEX_R_CNF */
typedef UCHAR TAF_AT_ROAMING_TYPE_ENUM;
typedef enum
{
    TAF_AT_ROAMING_TYPE_ROAMING_ENABLE              = 0,
    TAF_AT_ROAMING_TYPE_DOMESTIC_ROAMING_ONLY       = 1,
    TAF_AT_ROAMING_TYPE_INTERNATIONAL_ROAMING_ONLY  = 2,
    TAF_AT_ROAMING_TYPE_ROAMING_DISABLE             = 3,
    TAF_AT_ROAMING_TYPE_NO_CHANGE                   = 4
}TAF_AT_ROAMING_TYPE_VALUE;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    /* 0: setting reset when power loss, 1: retain setting after power cycling */
    UCHAR                                           ucChangeDuration; 

    /* preferred RAT */
    UCHAR                                           ucAcqOrder;/* 0:default, 1: 5G, 4: LTE */

    /* roaming type */
    TAF_AT_ROAMING_TYPE_ENUM                        ucRoamingtype;

    /* service domain */
    UCHAR                                           ucSrvDomain; /*1: PS only */

    /* LTE band setting */
#define TAF_AT_SERACH_CONFIG_MAX_LTE_BAND_NUM      2
    UINT64                                          aullLteBandInfo[TAF_AT_SERACH_CONFIG_MAX_LTE_BAND_NUM];

    /* NR band setting */
#define TAF_AT_SERACH_CONFIG_MAX_BAND_NUM          8
    UINT64                                          aullBandInfo[TAF_AT_SERACH_CONFIG_MAX_BAND_NUM];
}ST_ATC_SYSCFGEX_R_CNF_PARAMETER;


/* D_AT_EVENT_CELLLOCK    AT^CELLLOCK */
typedef struct
{
    UCHAR                                           ucEnable;
    NAS_RAT_ENUM                                    ucSetRat;
    UCHAR                                           ucLockType; /* 0: ARFCN lock, 1: cell lock */
    UINT32                                          ulArfcn; 
    UINT16                                          usPci;
    UCHAR                                           ucScsFlag;
    UINT16                                          usScs;
    UCHAR                                           ucBandFlag;
    UINT16                                          usBand;
}ST_ATC_CELLLOCK_PARAMETER;

/* D_AT_EVENT_CELLLOCK_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_CELLLOCK_CNF_PARAMETER;

/* D_AT_EVENT_CELLLOCK_R    AT^CELLLOCK */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CELLLOCK_R_PARAMETER;

/* D_AT_EVENT_CELLLOCK_R_CNF */
typedef struct
{
    /* 0: disable cell lock, 1: enable cell lock */
    UCHAR                                           ucEnable;
    /* 0: ARFCN lock , 1: cell lock */
    UCHAR                                           ucLockType;
    /* ARFCN */
    UINT32                                          ulArfcn;
    /* PCI */
    UINT16                                          usPci;
    /* sub carrier spacing 15:15KHz, 30:30KHz, 60:60KHz, 120:120KHz, 240:240KHz */
    UCHAR                                           ucScsFlag;
    UINT16                                          usScs;
    /* band */
    UCHAR                                           ucBandFlag;
    UINT16                                          usBand;
}ST_ATC_CELL_LOCK_ENTITY_STRU;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

#define TAF_AT_CELL_LOCK_RAT_NUMBER  2

    UCHAR                                           ucSetRat[TAF_AT_CELL_LOCK_RAT_NUMBER]; /* 1: 5G, 4: LTE */

    ST_ATC_CELL_LOCK_ENTITY_STRU                    stCellLockEntity[TAF_AT_CELL_LOCK_RAT_NUMBER];
}ST_ATC_CELLLOCK_R_CNF_PARAMETER;


/* D_AT_EVENT_HCSQ    AT^HCSQ */
typedef struct
{
    UCHAR                                           ucDiffThreshold;
    UCHAR                                           ucMinRptInterval;
}ST_ATC_HCSQ_PARAMETER;

/* D_AT_EVENT_HCSQ_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_HCSQ_CNF_PARAMETER;

/* D_AT_EVENT_HCSQ_R    AT^HCSQ */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_HCSQ_R_PARAMETER;

/* D_AT_EVENT_HCSQ_R_CNF */
typedef struct
{
    UCHAR                                           ucCurrRat; /* 1: 5G, 4: LTE */

    /* RSRQ :=realValue X 2*/
    UCHAR                                           ucRsrqFlag;
    SCHAR                                           cRsrq;

    /* RSRP */
    UCHAR                                           ucRsrpFlag;
    SHORT                                           sRsrp;

    /* SINR:=realValue X 10; unit: 0.1dB */
    UCHAR                                           ucSinrFlag;
    SHORT                                           sSinr;

    /* PHYSICAL CELL ID */
    USHORT                                          usPci;
}ST_ATC_HCSQ_COMMON_PARAMETER;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    /* get current setting */
    UCHAR                                           ucDiffThreshold;
    /* get current setting */
    UCHAR                                           ucMinRptInterval;

    ST_ATC_HCSQ_COMMON_PARAMETER                    stCommPara;

}ST_ATC_HCSQ_R_CNF_PARAMETER;

/* D_AT_EVENT_HCSQ_IND */
typedef struct
{
    ST_ATC_HCSQ_COMMON_PARAMETER                    stCommPara;
}ST_ATC_HCSQ_IND_PARAMETER;


/* D_AT_EVENT_CELLINFO    AT^CELLINFO */
typedef struct
{
    UCHAR                                           ucMode;
}ST_ATC_CELLINFO_PARAMETER;

/* D_AT_EVENT_CELLINFO_CNF */
typedef struct
{
    /* sub mode: TDD or FDD, 0 is TDD, 1 is FDD*/
    UCHAR                                           ucSubMode;
    /* PLMN ID */
    UINT32                                          ulPlmnId;
    /* CELL ID*/
#define TAF_AT_CELL_ID_NUM                    5
    UCHAR                                           aucCellId[TAF_AT_CELL_ID_NUM];
    /* PHYSICAL CELL ID */
    USHORT                                          usPci;
    /* TAC ID */
    UINT32                                          ulTac;
    /* band */
    UINT16                                          usBand;
    /* band width */
    UINT16                                          usBandWidth;
    /* SUB CARRIER SPACING */
    UINT16                                          usScs;
    /* FR type */
    UCHAR                                           ucFrType;
    /* DL CHANNEL */
    UINT32                                          ulDlChannel;
    /* UL CHANNEL */
    UINT32                                          ulUlChannel;
    /* RSSI */
    UCHAR                                           ucRssiFlag;
    SCHAR                                           cRssi;
    /* RSRQ */
    UCHAR                                           ucRsrqFlag;
    SCHAR                                           cRsrq;
    /* RSRP */
    UCHAR                                           ucRsrpFlag;
    SHORT                                           sRsrp;
    /* SINR:=realValue X 10; unit: 0.1dB */
    UCHAR                                           ucSinrFlag;
    SHORT                                           sSinr;
    /* VONR */
    UCHAR                                           ucVonr;
}ST_ATC_CELLINFO_CNF_NR_SCELL_STRU;

typedef struct
{
    /* sub mode: TDD or FDD, 0 is TDD, 1 is FDD*/
    UCHAR                                           ucSubMode;
    /* PHYSICAL CELL ID */
    USHORT                                          usPci;
    /* FR type */
    UCHAR                                           ucFrType;
    /* DL CHANNEL */
    UINT32                                          ulDlChannel;
    /* UL CHANNEL */
    UINT32                                          ulUlChannel;
    /* RSSI:=realValue; unit: dBm */
    UCHAR                                           ucRssiFlag;
    SCHAR                                           cRssi;
    /* RSRQ:=realValue X 2; unit: 0.5dB */
    UCHAR                                           ucRsrqFlag;
    SCHAR                                           cRsrq;
    /* RSRP:=realValue; unit: dBm */
    UCHAR                                           ucRsrpFlag;
    SHORT                                           sRsrp;
    /* SINR:=realValue X 10; unit: 0.1dB */
    UCHAR                                           ucSinrFlag;
    SHORT                                           sSinr;
    /* VONR */
    UCHAR                                           ucVonr;
}ST_ATC_CELLINFO_CNF_NR_NCELL_STRU;

typedef struct
{
    UCHAR                                           ucMode; /* 1: serving cell, 2: neig cell info */

    union{
        ST_ATC_CELLINFO_CNF_NR_SCELL_STRU           stScellInfoNr;
        ST_ATC_CELLINFO_CNF_NR_NCELL_STRU           stNcellInfoNr;
    } u;
}ST_ATC_CELLINFO_CNF_NR_STRU;

typedef struct
{
    /* sub mode: TDD or FDD, 0 is TDD, 1 is FDD */
    UCHAR                                           ucSubMode;
    /* PLMN ID */
    UINT32                                          ulPlmnId;
    /* CELL Global ID */
    UINT32                                          ulCGI;
    /* PHYSICAL CELL ID */
    USHORT                                          usPci;
    /* eNBID */
    UINT32                                          ulENBID;
    /* CELL ID */
    UCHAR                                           ucCellId;
    /* TAC ID */
    USHORT                                          usTac;
    /* band */
    UINT16                                          usBand;
    /* band width */
    UINT16                                          usBandWidth;
    /* DL CHANNEL */
    UINT32                                          ulDlChannel;
    /* UL CHANNEL */
    UINT32                                          ulUlChannel;
    /* RSSI */
    UCHAR                                           ucRssiFlag;
    SCHAR                                           cRssi;/* The value of RSSI [-101 25]     */
    /* RSRQ */
    UCHAR                                           ucRsrqFlag;
    SCHAR                                           cRsrq;/* -69 ~ 5 = The actual value(dB) * 2 */
    /* RSRP */
    UCHAR                                           ucRsrpFlag;
    SHORT                                           sRsrp;/* RSRP  (-156..-44)                 */
    /* SINR */
    UCHAR                                           ucSinrFlag;
    SHORT                                           sSinr;
    /* SNR */
    UCHAR                                           ucSnrFlag;
    SHORT                                           sSnr;
    /* UE category */
    UCHAR                                           ucCategory;
    /* pathloss */
    UCHAR                                           ucPathLoss;
    /* CQI */
    UCHAR                                           aucCQI[2];/*0xFF means invalid*/
    /* TX power */
    UCHAR                                           ucTxPower;
    /* TM */
    UCHAR                                           ucTm;
    /* QCI, reserved */
    UCHAR                                           ucQci;
    /* VOLTE, reserved */
    UCHAR                                           ucVolte;
    /* IMS SMS, reserved */
    UCHAR                                           ucImsSms;
    /* SIB2 PLMN R15 info present */
    UCHAR                                           ucSib2PlmnR15InfoPresent;
    /* SIB2 UPR layer ind */
    UCHAR                                           ucSib2UprLayerInd;
    /* restrict DCNR */
    UCHAR                                           ucRestrictDcnr;
}ST_ATC_CELLINFO_CNF_LTE_SCELL_STRU;

typedef struct
{
    /* PHYSICAL CELL ID <pcid>*/
    USHORT                                      usPci;
    /* RSSI */
    UCHAR                                       ucRssiFlag;
    SCHAR                                       cRssi;
    /* RSRQ */
    UCHAR                                       ucRsrqFlag;
    SCHAR                                       cRsrq;/* -69 ~ 5 = The actual value(dB) * 2 */
    /* RSRP */
    UCHAR                                       ucRsrpFlag;
    SHORT                                       sRsrp;/* RSRP  (-156..-44)                    */
    /* SINR */
    UCHAR                                       ucSinrFlag;
    SHORT                                       sSinr;
    /* srxlev*/
    UCHAR                                       ucSrxlevFlag;
    INT32                                       lSrxlev;
    /* squal*/    
    UCHAR                                       ucSqualFlag;    
    INT32                                       lSqual;
    SHORT                                       sRank;
}ST_ATC_CELLINFO_CNF_LTE_NCELL_INTRA_CELL_ENTITY_STRU;

typedef struct
{
    /*earfcn*/
    UINT32                                          ulEarfcn;
    
    UCHAR                                           ucNeiIntraCellNum;
    ST_ATC_CELLINFO_CNF_LTE_NCELL_INTRA_CELL_ENTITY_STRU intracellist[8];
    
    /*idle_mode 1:idle mode*/
    UCHAR                                           ucIdleMode;
    /* cell_resel_priority:0xFF means no priority,priority = ucCellReselectPrio/10,subpriority = (ucCellReselectPrio%10)/10*/
    UCHAR                                           ucCellReselectPrio;
    
    /* s_non_intra_search INTEGER(0..31)  OPTIONAL  -- 0xff means invaild**/
    UCHAR                                           ucSNonIntraSearch;
    
    /* thresh_serving_low INTEGER(0..31)*/
    UCHAR                                           ucThreshServingLow;
    
    /* s_intra_search INTEGER(0..31)  0xff means invaild*/
    UCHAR                                           ucSIntraSearch;
    
    /* Q_rxlevmin INTEGER(-70..-22)*/
    SCHAR                                           cQRxLevMin;
    
    /* Q_qualmin INTEGER(-34..-3) 0x7f  means invalid*/
    SCHAR                                           cQualMin;
}ST_ATC_CELLINFO_CNF_LTE_NCELL_INTRA_STRU;

typedef struct
{
    /* PHYSICAL CELL ID <pcid>*/
    USHORT                                          usPci;
    /* RSSI */
    UCHAR                                           ucRssiFlag;
    SCHAR                                           cRssi;
    /* RSRQ */
    UCHAR                                           ucRsrqFlag;
    SCHAR                                           cRsrq;/* -69 ~ 5 = The actual value(dB) * 2 */
    /* RSRP */
    UCHAR                                           ucRsrpFlag;
    SHORT                                           sRsrp;/* RSRP  (-156..-44)                    */
    /* SINR */
    UCHAR                                           ucSinrFlag;
    SHORT                                           sSinr;
    /* srxlev*/
    UCHAR                                           ucSrxlevFlag;
    INT32                                           lSrxlev;
    /* squal*/    
    UCHAR                                           ucSqualFlag;
    INT32                                           lSqual;
    SHORT                                           sRank;
}ST_ATC_CELLINFO_CNF_LTE_NCELL_INTER_CELL_ENTITY_STRU;

typedef struct
{
    /*earfcn*/
    UINT32                                          ulEarfcn;
    
    UCHAR                                           ucNeiInterCellNum;
    ST_ATC_CELLINFO_CNF_LTE_NCELL_INTER_CELL_ENTITY_STRU intercellist[16];
    
    /*idle_mode 1:idle mode*/
    UCHAR                                           ucIdleMode;
    /* cell_resel_priority:0xFF means no priority,priority = ucCellReselectPrio/10,subpriority = (ucCellReselectPrio%10)/10*/
    UCHAR                                           ucCellReselectPrio;
    /* threshX_low INTEGER(0..31)*/
    UCHAR                                           ucThreshXLow; 
    /* threshX_high INTEGER(0..31)*/
    UCHAR                                           ucThreshXHigh;
}ST_ATC_CELLINFO_CNF_LTE_NCELL_INTER_STRU;

typedef struct
{
    UCHAR                                           ucIntraCellQualInfoFlg;
    ST_ATC_CELLINFO_CNF_LTE_NCELL_INTRA_STRU        IntraCellQualInfo;
    UCHAR                                           ucInterCellQualInfoFlg;
    ST_ATC_CELLINFO_CNF_LTE_NCELL_INTER_STRU        InterCellQualInfo;
}ST_ATC_CELLINFO_CNF_LTE_NCELL_STRU;

typedef struct
{
    UCHAR                                           ucMode;

    union{
        ST_ATC_CELLINFO_CNF_LTE_SCELL_STRU          stScellInfoLte;
        ST_ATC_CELLINFO_CNF_LTE_NCELL_STRU          stNcellInfoLte;
    } u;
}ST_ATC_CELLINFO_CNF_LTE_STRU;

typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucCurrRat; /* 1: 5G, 4: LTE */

    union{
        ST_ATC_CELLINFO_CNF_NR_STRU                 stCellInfoNr;
        ST_ATC_CELLINFO_CNF_LTE_STRU                stCellInfoLte;
    } u;
}ST_ATC_CELLINFO_CNF_PARAMETER;


/* D_AT_EVENT_SGCELLINFOEX    AT+SGCELLINFOEX */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_SGCELLINFOEX_PARAMETER;

/* D_AT_EVENT_SGCELLINFOEX_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    UCHAR                                           ucCurrRat; /* 1: 5G, 4: LTE */

    union{
        ST_ATC_CELLINFO_CNF_NR_SCELL_STRU           stScellInfoNr;
        ST_ATC_CELLINFO_CNF_LTE_SCELL_STRU          stScellInfoLte;
    } u;
}ST_ATC_SGCELLINFOEX_CNF_PARAMETER;


/* D_AT_EVENT_RRCSTAT    AT^RRCSTAT */
typedef struct
{
    UCHAR                                           ucEnable;
}ST_ATC_RRCSTAT_PARAMETER;

/* D_AT_EVENT_RRCSTAT_CNF */
typedef ST_ATC_RSP_PARAMETER ST_ATC_RRCSTAT_CNF_PARAMETER;

/* D_AT_EVENT_RRCSTAT_R    AT^RRCSTAT */
typedef T_ATC_EMPTY_PARAMETER ST_ATC_RRCSTAT_R_PARAMETER;

/* D_AT_EVENT_RRCSTAT_R_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    /* 0: disable RRC state report; 1: enable RRC state report */
    UCHAR                                           ucEnable;

    /* 0: idle state; 1: connected state; 2: inactive state; 3: invalid state */
    UCHAR                                           ucRrcStat;
}ST_ATC_RRCSTAT_R_CNF_PARAMETER;

/* D_AT_EVENT_RRCSTAT_IND */
typedef struct
{
    /* 0: idle state; 1: connected state; 2: inactive state; 3: invalid state */
    UCHAR                                           ucRrcStat;
}ST_ATC_RRCSTAT_IND_PARAMETER;


/* D_AT_EVENT_NWCFG    AT^NWCFG */
typedef struct
{
    CHAR                                            CommonATName[D_ATC_P_COMM_AT_NAME_SIZE_MAX+1];
    UCHAR                                           ucParmFlagBitMap;
    UCHAR                                           ucParam[D_MAX_NAS_AT_PARAM_NUM];
}ST_ATC_NWCFG_PARAMETER;

/* D_AT_EVENT_NWCFG_CNF */
typedef struct
{
    UCHAR                                           ucValue; /* 0: OK  1: ERROR */
    USHORT                                          usCause;

    CHAR                                            CommonATName[D_ATC_P_COMM_AT_NAME_SIZE_MAX+1];

    UCHAR                                           ucParmFlagBitMap;
    UCHAR                                           ucParam[D_MAX_NAS_AT_PARAM_NUM];
}ST_ATC_NWCFG_CNF_PARAMETER;


#ifdef __cplusplus
}
#endif

#endif



