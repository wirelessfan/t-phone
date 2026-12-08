/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_version.c
Description : AP firmware version reporting.
History:
***************************************************************************/

#include "ap_version.h"

#include "ap_version_autogen.h"

const char g_ap_version_banner[] =
    "AP: version=" AP_VERSION " git=" AP_VERSION_GIT_VERSION " build=" AP_VERSION_BUILD_TIME;
const char g_ap_product_name[] = AP_PRODUCT_NAME;
const char g_ap_model_name[] = AP_MODEL_NAME;

const char *ap_version_banner(void)
{
    return g_ap_version_banner;
}
