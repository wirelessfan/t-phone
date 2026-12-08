/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_version.h
Description : AP firmware version reporting.
History:
***************************************************************************/

#ifndef AP_VERSION_H
#define AP_VERSION_H

#ifdef __cplusplus
extern "C" {
#endif

extern const char g_ap_version_banner[];
extern const char g_ap_product_name[];
extern const char g_ap_model_name[];

const char *ap_version_banner(void);

#ifdef __cplusplus
}
#endif

#endif /* AP_VERSION_H */
