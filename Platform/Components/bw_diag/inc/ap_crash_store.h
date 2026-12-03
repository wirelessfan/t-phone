/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : ap_crash_store.h
Description : Persistent storage for AP crash records.
History:
***************************************************************************/

#ifndef AP_CRASH_STORE_H
#define AP_CRASH_STORE_H

/* Directory event ID and acknowledged report use the same LittleFS attribute. */
#define AP_CRASH_EVENT_ID_ATTR 0x74u
#define AP_CRASH_EVENT_ID_SIZE 32u

#if defined(ENABLE_U560_AP_CRASH_STORE) && (ENABLE_U560_AP_CRASH_STORE == 1)
int u560_ap_crash_store_begin(void);
void u560_ap_crash_store_putc(char ch);
void u560_ap_crash_store_checkpoint(void);
void u560_ap_crash_store_pending(void);
#else
static inline int u560_ap_crash_store_begin(void) { return 0; }
static inline void u560_ap_crash_store_putc(char ch) { (void)ch; }
static inline void u560_ap_crash_store_checkpoint(void) { }
static inline void u560_ap_crash_store_pending(void) { }
#endif

#endif /* AP_CRASH_STORE_H */
