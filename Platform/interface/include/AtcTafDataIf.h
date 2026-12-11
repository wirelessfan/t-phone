/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : AtcTafDataIf.h
Description : data related request and response parameter definition.
History:
***************************************************************************/
#ifndef _ATCTAF_DATAIF_H_
#define _ATCTAF_DATAIF_H_


#ifdef __cplusplus
extern "C" {
#endif

#include "AtcTafComm.h"


/*--------------------------------------------
---------------------------------------------*/

/*D_AT_EVENT_CGDCONT            AT+CGDCONT= 
ucPdpTypeValue:
NAS_PDP_TYPE_NULL                           = 0,
NAS_PDP_TYPE_IPV4,
NAS_PDP_TYPE_IPV6,
NAS_PDP_TYPE_IPV4V6,
NAS_PDP_TYPE_NON_IP,
NAS_PDP_TYPE_UNSTRUCTURED,
NAS_PDP_TYPE_ETHERNET
*/
#define NAS_SM_MAX_APN_LENGTH                   100
typedef struct
{
    UCHAR                                           ucCidFlag;
    UCHAR                                           ucCid;
    UCHAR                                           ucPdpTypeFlg;
    UCHAR                                           ucPdpTypeValue;
    UCHAR                                           ucApnLen;
    UCHAR                                           aucApnValue[NAS_SM_MAX_APN_LENGTH-1];
    UCHAR                                           ucD_comp;
    UCHAR                                           ucH_comp;
    UCHAR                                           ucIpv4AddrAlloc;
    UCHAR                                           ucRequestType;
    UCHAR                                           ucPCscfDiscovery;
    UCHAR                                           ucImCnSignallingFlagInd;
    UCHAR                                           ucNSLPI;
    UCHAR                                           ucSecurePco;
    UCHAR                                           ucIpv4MtuDiscovery;
    UCHAR                                           ucLocalAddrInd;
    UCHAR                                           ucNonIpMtuDiscovery;
    UCHAR                                           ucReliableDataService;
    UCHAR                                           ucSscMode;
    UCHAR                                           aSNssai[9];         /* ucSnssai[0]:indicates the number of octets of the <S-NSSAI> */
    UCHAR                                           ucPrefAccessType;
    UCHAR                                           ucRQoSInd;
    UCHAR                                           ucMh6Pdu;
    UCHAR                                           ucAlwaysOnReq;
    UCHAR                                           ucOldCid;
    UCHAR                                           ucEthernetMtuDiscovery;
} ST_ATC_CGDCONT_PARAMETER;

/*D_AT_EVENT_CGDCONT_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGDCONT_CNF_PARAMETER;

/*D_AT_EVENT_CGDCONT_R          AT+CGDCONT?*/
typedef T_ATC_EMPTY_PARAMETER                       ST_ATC_CGDCONT_R_PARAMETER;

/*D_AT_EVENT_CGDCONT_R_CNF*/
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucPdpType;
    UCHAR                                           ucApnLen;
    UCHAR                                           aucApnValue[NAS_SM_MAX_APN_LENGTH-1];
    UCHAR                                           ucIPv4AddrAlloc;
    UCHAR                                           ucRequestType;
    UCHAR                                           ucPCscfDiscovery;
    UCHAR                                           ucImCnSignallingFlagInd;
    UCHAR                                           ucNSLPI;
    UCHAR                                           ucSecurePcoReq;
    UCHAR                                           ucIpv4MtuDiscovery;
    UCHAR                                           ucLocalAddrInd;
    UCHAR                                           ucNonIpMtuDiscovery;
    UCHAR                                           ucReliableDataServ;
    /*for NR only para - begin*/
    UCHAR                                           ucSscMode;
    UCHAR                                           aSNssai[9];         /* ucSnssai[0]:indicates the number of octets of the <S-NSSAI> */
    CHAR                                            ucRQoSInd;
    UCHAR                                           ucMH6Pdu;
    UCHAR                                           ucReqAlwaysOnInd;
    /*for NR only para - end*/
}ST_ATC_PDP_CONTEXT_STRU;

typedef struct
{
    UCHAR                                           ucCnt;
#define D_ATC_CGDCONT_MAX_PDP_CONTEXT_NUM           15
    ST_ATC_PDP_CONTEXT_STRU                         astPdpContext[D_ATC_CGDCONT_MAX_PDP_CONTEXT_NUM];
}ST_ATC_CGDCONT_R_CNF_PARAMETER;


/*D_AT_EVENT_CGDSCONT           AT+CGDSCONT=*/
typedef struct
{
    UCHAR                                           ucCidFlag;
    UCHAR                                           ucCid;
    UCHAR                                           ucP_cidFlg;
    UCHAR                                           ucP_cid;
    UCHAR                                           ucD_comp;
    UCHAR                                           ucH_comp;
    UCHAR                                           ucImCnSignallingFlagInd;
}ST_ATC_CGDSCONT_PARAMETER;

/*D_AT_EVENT_CGDSCONT_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGDSCONT_CNF_PARAMETER;


/*D_AT_EVENT_CGDSCONT_R         AT+CGDSCONT?*/
typedef T_ATC_EMPTY_PARAMETER                       ST_ATC_CGDSCONT_R_PARAMETER;

/*D_AT_EVENT_CGDSCONT_R_CNF*/
typedef struct
{
    UCHAR                                           ucCid;                          /* rang: 1-62                       */
    UCHAR                                           ucP_cid;                        /* rang: 0-62                       */
    UCHAR                                           ucImCnSignFlgInd;               /* indicates to the network whether the PDP context is for IM  CN subsystem-related signalling only or not. */
}ST_ATC_SINGLE_PDP_FLOW_INFO_STUR;

typedef struct
{
    UCHAR                                           ucCnt;
#define D_ATC_MAX_NON_DEFAULT_QOS_FLOW_NUM          62
    ST_ATC_SINGLE_PDP_FLOW_INFO_STUR                aPdnParamInfo[D_ATC_MAX_NON_DEFAULT_QOS_FLOW_NUM];
}ST_ATC_CGDSCONT_R_CNF_PARAMETER;


/*D_AT_EVENT_CGACT              AT+CGACT=*/
typedef struct
{
    UCHAR                                           ucStateFlag;
    UCHAR                                           ucState;
    UCHAR                                           ucCidCnt;
    UCHAR                                           aucCid[D_ATC_MAX_CID];
}ST_ATC_CGACT_PARAMETER;

/*D_AT_EVENT_CGACT_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGACT_CNF_PARAMETER;

/*D_AT_EVENT_CGACT_R            AT_CGACT?*/
typedef T_ATC_EMPTY_PARAMETER                       ST_ATC_CGACT_R_PARAMETER;

/*D_AT_EVENT_CGACT_R_CNF*/
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucState;
    UCHAR                                           ucCidType;
}ST_ATC_SINGLE_PDP_FLOW_STATE_STRU;

typedef struct
{
    UCHAR                                           ucCnt;
    ST_ATC_SINGLE_PDP_FLOW_STATE_STRU               aState[D_MAX_PDP_FLOW_NUM];
}ST_ATC_CGACT_R_CNF_PARAMETER;


/*D_AT_EVENT_C5GQOS             AT+C5GQOS=*/
typedef struct
{
    UCHAR                                           ucCidFlag;
    UCHAR                                           ucCid;
    UCHAR                                           ucQciFlag;
    UCHAR                                           ucQci;
    UCHAR                                           ucBrFlag;
    UINT32                                          ulDl_Gbr;
    UCHAR                                           ucDl_GbrUnit;
    UINT32                                          ulUl_Gbr;
    UCHAR                                           ucUl_GbrUnit;
    UINT32                                          ulDl_Mbr;
    UCHAR                                           ucDl_MbrUnit;
    UINT32                                          ulUl_Mbr;
    UCHAR                                           ucUl_MbrUnit;
}ST_ATC_C5GQOS_PARAMETER;

/*D_AT_EVENT_C5GQOS_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_C5GQOS_CNF_PARAMETER;

/*D_AT_EVENT_C5GQOS_R_CNF*/
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           uc5QI;
    UINT64                                          ullDlGFBRValue;
    UINT64                                          ullUlGFBRValue;
    UINT64                                          ullDlMFBRValue;
    UINT64                                          ullUlMFBRValue;
}ST_ACT_ONE_5GQOS_PARA_STRU;

typedef struct
{
    UCHAR                                           ucCnt;
    ST_ACT_ONE_5GQOS_PARA_STRU                      aQosFlowRead[D_MAX_PDP_FLOW_NUM];
}ST_ATC_C5GQOS_R_CNF_PARAMETER;


/*D_AT_EVENT_CGCONTRDP      AT+CGCONTRDP*/
/* +CGSCONTRDP command parameter structure */
/* +CGTFTRDP command parameter structure */
/* +C5GQOSRDP command parameter structure */
/* //+CGAPNRC command parameter structure */
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucCidFlag;
}ST_ATC_ONLY_CID_PARAMETER;



/*D_AT_EVENT_CGCONTRDP_CNF*/
#define D_ATC_PDP_ADDR_MAX_LEN                      12

#define D_ATC_IPV4_ADDR_LEN                         (4)
#define D_ATC_IPV6_ADDR_LEN                         (16)
#define D_ATC_GATEWAY_ADDR_LEN                      2

typedef struct
{
    UCHAR                                           ucGwaddrLen;
    UCHAR                                           aucGwAddr[D_ATC_GATEWAY_ADDR_LEN];                       /* <gw_addr>:shows the Gateway Address of the MT. The string is given as dot-separated numeric (0-255) parameters */
    UCHAR                                           ucIpv4DNSPrimAddrLen;
    UCHAR                                           aucIpv4DNSPrimAddr[D_ATC_IPV4_ADDR_LEN];                /* <DNS_prim_addr>:shows the IPV4 address of the primary DNS server */
    UCHAR                                           ucIpv4DNSSecAddrLen;
    UCHAR                                           aucIpv4DNSSecAddr[D_ATC_IPV4_ADDR_LEN];                 /* <DNS_sec_addr>:shows the IPV4 address of the secondary DNS server */
    UCHAR                                           ucIpv4PCSCFPrimAddrLen;
    UCHAR                                           aucIpv4PCSCFPrimAddr[D_ATC_IPV4_ADDR_LEN];              /* <P_CSCF_prim_addr>:shows the IPV4 address of the primary P-CSCF server */
    UCHAR                                           ucIpv4PCSCFSecAddrLen;
    UCHAR                                           aucIpv4PCSCFSecAddr[D_ATC_IPV4_ADDR_LEN];               /* <P_CSCF_sec_addr>:shows the IPV4 address of the secondary P-CSCF server */
    UCHAR                                           ucIpv4PCSCFTriAddrLen;
    UCHAR                                           aucIpv4PCSCFTriAddr[D_ATC_IPV4_ADDR_LEN];               /* shows the IPV4 address of the Third P-CSCF server */
    UCHAR                                           ucIpv6DNSPrimAddrLen;
    UCHAR                                           aucIpv6DNSPrimAddr[D_ATC_IPV6_ADDR_LEN];                /* <DNS_prim_addr>:shows the IPV6 address of the primary DNS server */
    UCHAR                                           ucIpv6DNSSecAddrLen;
    UCHAR                                           aucIpv6DNSSecAddr[D_ATC_IPV6_ADDR_LEN];                 /* <DNS_sec_addr>:shows the IPV6 address of the secondary DNS server */
    UCHAR                                           ucIpv6PCSCFPrimAddrLen;
    UCHAR                                           aucIpv6PCSCFPrimAddr[D_ATC_IPV6_ADDR_LEN];              /* <P_CSCF_prim_addr>:shows the IPV6 address of the primary P-CSCF server */
    UCHAR                                           ucIpv6PCSCFSecAddrLen;
    UCHAR                                           aucIpv6PCSCFSecAddr[D_ATC_IPV6_ADDR_LEN];               /* <P_CSCF_sec_addr>:shows the IPV6 address of the secondary P-CSCF server */
    UCHAR                                           ucIpv6PCSCFTriAddrLen;
    UCHAR                                           aucIpv6PCSCFTriAddr[D_ATC_IPV6_ADDR_LEN];               /* shows the IPV6 address of the Third P-CSCF server */
    UCHAR                                           ucIMCNSignallingFlg;
    UCHAR                                           ucIMCNSignalling;
    UCHAR                                           ucLIPAIndFlg;
    UCHAR                                           ucLIPAInd;                                          /* <LIPA_indication>: indicates that the PDP context provides connectivity using a LIPA PDN connection
                                                                                                         *  0: D_RECEIVE_USING_LIPA
                                                                                                         *  1: D_NOT_RECEIVE_USING_LIPA*/
    UCHAR                                           ucIPv4MTUFlg;
    USHORT                                          usIPv4MTU;                                          /* <IPv4_MTU>:shows the IPv4 MTU size in octets     */
    UCHAR                                           ucWLANOffloadFlg;
    UCHAR                                           ucWLANOffload;                                      /* <WLAN_Offload>:indicates whether traffic can be offloaded using the specified PDN connection via a WLAN or not */
    UCHAR                                           ucLocalAddrIndFlg;
    UCHAR                                           ucLocalAddrInd;                                     
    UCHAR                                           ucNonIPMTUFlg;
    USHORT                                          usNonIPMTU;                                         /* <Non-IP_MTU>:shows the Non-IP MTU size in octets */
    UCHAR                                           ucServingPLMNRateCtrValueFlg;
    USHORT                                          usServingPLMNRateCtrValue;                          /* <Serving_PLMN_rate_control_value>:indicates the maximum number of uplink messages the UE is allowed to send in a 6 minute interval */
    UCHAR                                           ucRdsFlg;
    UCHAR                                           ucRds;
    UCHAR                                           ucPsDataOffFlg;
    UCHAR                                           ucPsDataOff;
} ST_ATC_NW_PCO_SET_INFO_STRU;

typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucBearerId;
    UCHAR                                           ucApnLen;
    UCHAR                                           auApncValue[NAS_SM_MAX_APN_LENGTH];
    UCHAR                                           ucPdpType;
    UCHAR                                           aucLocalAddr[D_ATC_PDP_ADDR_MAX_LEN];
    ST_ATC_NW_PCO_SET_INFO_STRU                     NwPcoInfo;
    UCHAR                                           ucPduSessionId;
    UCHAR                                           ucQfi;
    UCHAR                                           ucSscMode;
    UCHAR                                           aSNssai[9];             /* ucSnssai[0]:indicates the number of octets of the <S-NSSAI> */
    UINT32                                          ulRqTimerValue;
    UCHAR                                           ucAlwaysOnIndicate;
    UCHAR                                           ucSmCauseForUrsp;
    UCHAR                                           ucReqApnLen;
    UCHAR                                           auReqApncValue[NAS_SM_MAX_APN_LENGTH];
    UCHAR                                           ucReqPdpType;
    UCHAR                                           aReqSNssai[9];         /* ucSnssai[0]:indicates the number of octets of the <S-NSSAI> */
}ST_ATC_PDP_CONTEXT_DYNAMIC_PARA_STRU;

typedef struct
{
    UCHAR                                           ucCnt;
    UCHAR                                           ucResult;
    ST_ATC_PDP_CONTEXT_DYNAMIC_PARA_STRU            aPdpDynamicPara[D_ATC_CGDCONT_MAX_PDP_CONTEXT_NUM];
} ST_ATC_CGCONTRDP_CNF_PARAMETER;


/*D_AT_EVENT_CGTFT      +CGTFT*/
typedef struct
{
    UCHAR                                           ucCidFlag;
    UCHAR                                           ucCid;
    UCHAR                                           ucPacketFilterIdentifierFlag;
    UCHAR                                           ucPacketFilterIdentifier;
    UCHAR                                           ucEvaluationPrecedenceIndex;
    UCHAR                                           ucRemoteAddressAndSubnetMaskLen;
    UCHAR                                           aucRemoteAddressAndSubnetMaskValue[32];
    UCHAR                                           ucProtocolNumber_NextHeaderFlag;
    UCHAR                                           ucProtocolNumber_NextHeader;
    UCHAR                                           ucLocalPortRangeLen;
    USHORT                                          ausLocalPortRangeValue[2];
    UCHAR                                           ucRemotePortRangeLen;
    USHORT                                          ausRemotePortRangeValue[2];
    UCHAR                                           ucIpsecSpiFlag;
    UINT32                                          ulIpsecSpi;
    UCHAR                                           ucTosAndMask_TracfficClassAndMaskLen;
    UCHAR                                           aucTosAndMask_TracfficClassAndMaskValue[2];
    UCHAR                                           ucFlowLabelFlag;
    UINT32                                          ulFlowLabel;
    UCHAR                                           ucDirection;
    UCHAR                                           ucLocalAddressAndSubnetMaskLen;
    UCHAR                                           aucLocalAddressAndSubnetMaskValue[32];
    UCHAR                                           ucQri;
    UCHAR                                           ucTrafSegregation;
}ST_ATC_CGTFT_PARAMETER;
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGTFT_CNF_PARAMETER;



/*D_AT_EVENT_CGCMOD             AT+CGCMOD*/
typedef struct
{
    UCHAR                                           ucCidCnt;
    UCHAR                                           aucCid[D_ATC_MAX_CID];
}ST_ATC_CGCMOD_PARAMETER;

/*D_AT_EVENT_CGCMOD_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGCMOD_CNF_PARAMETER;


/*D_AT_EVENT_CGPADDR        AT+CGPADDR[=<cid>[,<cid>[,...]]]*/
typedef struct
{
    UCHAR                                           ucCidCnt;
    UCHAR                                           aucCid[D_ATC_MAX_CID];
}ST_ATC_CGPADDR_PARAMETER;

/*D_AT_EVENT_CGPADDR_CNF*/
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucPdpIPV4AddrFlg;
    UCHAR                                           ucPdpIPV6AddrFlg;
    UCHAR                                           aucPdpIPV4Addr[D_ATC_IPV4_ADDR_LEN];
    UCHAR                                           aucPdpIPV6Addr[D_ATC_IPV6_ADDR_LEN];
}ST_ATC_SINGLE_PDP_ADDRESS_INFO_STRU;

typedef struct
{
    UCHAR                                           ucCnt;
    ST_ATC_SINGLE_PDP_ADDRESS_INFO_STRU             aPdpAddr[D_MAX_PDP_FLOW_NUM];
}ST_ATC_CGPADDR_CNF_PARAMETER;

/*D_AT_EVENT_CGEREP     AT+CGEREP*/
typedef struct
{
    UCHAR                                           ucMode;
}ST_ATC_CGEREP_PARAMETER;

/*D_AT_EVENT_CGEREP_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGEREP_CNF_PARAMETER;


/*D_AT_EVENT_CGATT      AT+CGATT*/
typedef ST_ATC_CMD_PARAMETER                        ST_ATC_CGATT_PARAMETER;

/*D_AT_EVENT_CGATT_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGATT_CNF_PARAMETER;


/*D_AT_EVENT_CGAUTH     AT+CGAUTH*/
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucAuthProt;
    UCHAR                                           aucUsername[100];
    UCHAR                                           aucPassword[100];
}ST_ATC_CGAUTH_PARAMETER;

/*D_AT_EVENT_CGAUTH_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGAUTH_CNF_PARAMETER;

/*D_AT_EVENT_CGDATA_CNF         AT+CGDATA=*/
typedef struct
{
    UCHAR                                           ucL2ProtocolType; /*L2_PROTOCOL_TYPE*/
    UCHAR                                           ucCid;
}ST_ATC_CGDATA_PARAMETER;

/*D_AT_EVENT_CGDATA_CNF*/
typedef ST_ATC_RSP_PARAMETER                        ST_ATC_CGDATA_CNF_PARAMETER;


/* ^IPOPEN command parameter structure */
#define D_ATC_P_IPOPEN_IP_SIZE_MAX                16                                   /* ^IPOPEN:number max length                 */
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucSocketIndex;  // for user(from AT)
    UCHAR                                           ucType; //1:tcp  2:udp
    UCHAR                                           ucRemoteIPLen;
    UCHAR                                           aucRemoteIP[D_ATC_P_IPOPEN_IP_SIZE_MAX];
    USHORT                                          usRemotePort;
}ST_ATC_IPOPEN_PARAMETER;

#define D_ATC_P_IPRECV_DATA_SIZE_MAX                2048                                   /* ^IPDATA:data max length                 */
#define D_ATC_P_IPSEND_DATA_SIZE_MAX                1024                                   /* ^IPSEND:data max length                 */
/* ^IPSEND command parameter structure */
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucSocketIndex;
    UCHAR                                           ucMode; //1:limited data  2:long data
    UINT16                                          usIPDataLen;
    UCHAR                                           aucIPData[D_ATC_P_IPSEND_DATA_SIZE_MAX];
}ST_ATC_IPSEND_PARAMETER;


/* ^IPCLOSE command parameter structure */
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucSocketIndex;
}ST_ATC_IPCLOSE_PARAMETER;


/* +PING command parameter structure */
#define D_ATC_P_PING_DEFAULT_CID                    5
#define D_ATC_P_PING_MAX_TARGET_SIZE                64
#define D_ATC_P_PING_MIN_TIMEOUT                    1
#define D_ATC_P_PING_MAX_TIMEOUT                    255
#define D_ATC_P_PING_MIN_PING_NUM                   1
#define D_ATC_P_PING_MAX_PING_NUM                   10
#define D_ATC_P_PING_MIN_DATASIZE                   32
#define D_ATC_P_PING_MAX_DATASIZE                   1460
typedef struct
{
    UCHAR                                           ucCid;
    UCHAR                                           ucTargetLen;
    UCHAR                                           aucTarget[D_ATC_P_PING_MAX_TARGET_SIZE];
    UCHAR                                           ucTimeout; /* 1-255, unit is second, default is 4 */
    UCHAR                                           ucPingNum; /* 1-10, default is 4, set the max time of ping request */
    USHORT                                          usDataSize; /* data size, defaule is 32 */
}ST_ATC_PING_PARAMETER;


#ifdef __cplusplus
}
#endif

#endif


