/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : AtcTafSimIf.h
Description : sim related request and response parameter definition.
History:
***************************************************************************/

#ifndef _ATCTAF_SIMIF_H_
#define _ATCTAF_SIMIF_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "AtcTafComm.h"

/*D_AT_EVENT_CIMI               AT+CIMI*/
typedef T_ATC_EMPTY_PARAMETER ST_ATC_CIMI_PARAMETER;

/*D_AT_EVENT_CIMI_CNF*/
typedef struct
{
    UCHAR                       ucResult;
    UCHAR                       ucImsiLen;
#define D_ATC_MAX_IMSI_LEN      15
    UCHAR                       aucImsi[D_ATC_MAX_IMSI_LEN];
}ST_ATC_CIMI_CNF_PARAMETER;


/*D_AT_EVENT_CPIN               AT+CPIN=<pin>[,<newpin>]*/
#define D_ATC_P_CPIN_PIN_SIZE_MAX                   8                                   /* +CPIN:pin max size                       */
#define D_ATC_P_CPIN_NEWPIN_SIZE_MAX                8                                   /* +CPIN:newpin max size                    */
typedef struct
{
    UCHAR                                           ucNewPinFlg;
    UCHAR                                           aucPin[D_ATC_P_CPIN_PIN_SIZE_MAX];
    UCHAR                                           aucNewPin[D_ATC_P_CPIN_NEWPIN_SIZE_MAX];
}ST_ATC_CPIN_PARAMETER;

/*D_AT_EVENT_CPIN_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CPIN_CNF_PARAMETER;

/*D_AT_EVENT_CPIN_R             AT+CPIN?*/
typedef T_ATC_EMPTY_PARAMETER                       ST_ATC_CPIN_R_PARAMETER;


/*D_AT_EVENT_CPIN_R_CNF*/
typedef enum
{
    ATC_CPIN_CODE_NOT_PRESENT                       = 0,
    ATC_CPIN_CODE_READY,
    ATC_CPIN_CODE_SIM_PIN,
    ATC_CPIN_CODE_SIM_PUK,
    ATC_CPIN_CODE_SIM_PIN2,
    ATC_CPIN_CODE_SIM_PUK2
}ATC_CPIN_CODE_ENUM_VAL;
typedef UCHAR ATC_CPIN_CODE_ENUM;

typedef struct
{
    ATC_CPIN_CODE_ENUM                              ucPinCode;
    USHORT                                          usCmeErrCode;
}ST_ATC_CPIN_RSP_PARAMETER;


/*D_AT_EVENT_CPWD               AT+CPWD=<fac>,<oldpwd>,<newpwd>*/
#define D_ATC_P_CPWD_OLDPWD_SIZE_MAX                8                                   /* +CPWD:old pwd max length                 */
#define D_ATC_P_CPWD_NEWPWD_SIZE_MAX                8                                   /* +CPWD:new pwd max length                 */
typedef struct
{
    UCHAR                                           ucFac;
    UCHAR                                           ucOldPwdLen;
    UCHAR                                           aucOldPwd[D_ATC_P_CPWD_OLDPWD_SIZE_MAX];
    UCHAR                                           ucNewPwdLen;
    UCHAR                                           aucNewPwd[D_ATC_P_CPWD_NEWPWD_SIZE_MAX];
}ST_ATC_CPWD_PARAMETER;

/*D_AT_EVENT_CPWD_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CPWD_CNF_PARAMETER;

/*D_AT_EVENT_CLCK               AT+CLCK=<fac>,<mode>[,<passwd>[,<class>]]*/
typedef enum
{
    D_ATC_CLCK_MODE_UNLOCK                          = 0,
    D_ATC_CLCK_MODE_LOCK,
    D_ATC_CLCK_MODE_INQURE
}TAF_AT_CLCK_MODE_VALUE;
typedef UCHAR TAF_AT_CLCK_MODE_ENUM;

#define D_ATC_P_CLCK_PASSWD_SIZE_MAX                8                                   /* +CLCK:<passwd>                           */

typedef struct
{
    UCHAR                                           ucFac;
    TAF_AT_CLCK_MODE_ENUM                           ucMode;
    UCHAR                                           ucPassWdFlag;
    UCHAR                                           ucPassWdLen;
    UCHAR                                           aucPassWd[D_ATC_P_CLCK_PASSWD_SIZE_MAX];
    UCHAR                                           ucClassFlag;
    UCHAR                                           ucClass;
}ST_ATC_CLCK_PARAMETER;

/*D_AT_EVENT_CLCK_CNF*/
typedef enum
{
    D_ATC_CLCK_STATE_UNLOCK                         = 0,
    D_ATC_CLCK_STATE_LOCK
}TAF_AT_CLCK_STATE_ENUM_VAL;
typedef UCHAR                                       TAF_AT_CLCK_STATE_ENUM;
typedef struct
{
    UCHAR                                           ucResult;
    TAF_AT_CLCK_STATE_ENUM                          ucClckState;
    USHORT                                          usCmeErrCode;
}ST_AT_CLCK_CNF_PARAMETER;

typedef enum
{
    D_ATC_PIN_CODE_READY = 0,                                                /* 0 */
    D_ATC_PIN_CODE_SIM_PIN,                                                  /* 1 */
    D_ATC_PIN_CODE_SIM_PUK,                                                  /* 2 */
    D_ATC_PIN_CODE_PHSIM_PIN,                                                /* 3 */
    D_ATC_PIN_CODE_PHFSIM_PIN,                                               /* 4 */
    D_ATC_PIN_CODE_PHFSIM_PUK,                                               /* 5 */
    D_ATC_PIN_CODE_SIM_PIN2,                                                 /* 6 */
    D_ATC_PIN_CODE_SIM_PUK2,                                                 /* 7 */
    D_ATC_PIN_CODE_PHNET_PIN,                                                /* 8 */
    D_ATC_PIN_CODE_PHNET_PUK,                                                /* 9 */
    D_ATC_PIN_CODE_PHNETSUB_PIN,                                             /* 10 */
    D_ATC_PIN_CODE_PHNETSUB_PUK,                                             /* 11 */
    D_ATC_PIN_CODE_PHSP_PIN,                                                 /* 12 */
    D_ATC_PIN_CODE_PHSP_PUK,                                                 /* 13 */
    D_ATC_PIN_CODE_PHCORP_PIN,                                               /* 14 */
    D_ATC_PIN_CODE_PHCORP_PUK,                                               /* 15 */
    D_ATC_PIN_CODE_MAX_CODE_NUM
}TAF_AT_PIN_CODE_VALUE;
typedef UCHAR TAF_AT_PIN_CODE_ENUM;


/*D_AT_EVENT_CPINR              AT+CPINR[=<sel_code>]*/
typedef struct
{
    TAF_AT_PIN_CODE_ENUM                            ucPinCode;
}ST_ATC_CPINR_PARAMETER;

/*D_AT_EVENT_CPINR_CNF*/
typedef struct
{
    UCHAR                                           ucResult;
    UINT32                                          ulPinInd;
    UCHAR                                           aucRetries[D_ATC_PIN_CODE_MAX_CODE_NUM + 1];
    USHORT                                          usCmeErrCode;
}ST_ATC_CPINR_CNF_PARAMETER;

/*D_AT_EVENT_BWCPIN             AT+BWCPIN=<code>*/
typedef enum
{
    D_ATC_PIN_TYPE_PIN1                             = 0,
    D_ATC_PIN_TYPE_PIN2                             = 3
}TAF_AT_BWCPIN_PIN_TYPE_VALUE;
typedef UCHAR TAF_AT_BWCPIN_PIN_TYPE_ENUM;

typedef enum
{
    D_ATC_PIN_PUK_MODE_COMM_OPER_CHANGE             = 0,
    D_ATC_PIN_PUK_MODE_COMM_OPER_UNBLOCK
}TAF_AT_BWCPIN_MODE_VALUE;
typedef UCHAR TAF_AT_BWCPIN_MODE_ENUM;

typedef struct
{
    TAF_AT_BWCPIN_PIN_TYPE_ENUM                     ucPinType;
    TAF_AT_BWCPIN_MODE_ENUM                         ucPinMode;
    UCHAR                                           aucOldPin[D_ATC_P_CPIN_PIN_SIZE_MAX];
    UCHAR                                           aucNewPin[D_ATC_P_CPIN_NEWPIN_SIZE_MAX];
}ST_ATC_BWCPIN_PARAMETER;

/*D_AT_EVENT_BWCPIN_CNF                         */
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_BWCPIN_CNF_PARAMETER;


#ifdef __cplusplus
}
#endif

#endif


