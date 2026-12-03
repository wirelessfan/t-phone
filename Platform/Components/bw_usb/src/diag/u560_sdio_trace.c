/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_sdio_trace.c
Description : SDIO trace reporting over AP diagnostics.
History:
***************************************************************************/

#include "u560_sdio_trace.h"

#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB)
#include "ap_diag/msg_wifi_sdio.h"
#endif

int u560_sdio_trace_event(uint16_t event_id,
                          uint16_t flags,
                          uint32_t arg0,
                          uint32_t arg1,
                          uint32_t arg2)
{
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB)
    return ap_diag_msg_wifi_sdio_trace(event_id, flags, arg0, arg1, arg2);
#else
    (void)event_id;
    (void)flags;
    (void)arg0;
    (void)arg1;
    (void)arg2;
    return 0;
#endif
}

void u560_sdio_trace_set_enabled(uint32_t enabled)
{
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB)
    ap_diag_msg_wifi_sdio_trace_set_enabled(enabled);
#else
    (void)enabled;
#endif
}

uint32_t u560_sdio_trace_enabled(void)
{
#if defined(ENABLE_U560_USB) && (ENABLE_U560_USB)
    return ap_diag_msg_wifi_sdio_trace_enabled();
#else
    return 0U;
#endif
}
