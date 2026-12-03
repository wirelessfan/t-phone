/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : u560_vsleep_profile.h
Description : Sleep profiling and wake event tracking.
History:
***************************************************************************/

#ifndef U560_VSLEEP_PROFILE_H
#define U560_VSLEEP_PROFILE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* AP-to-CP wake request sources. These identify the lowest-level doorbell
 * write, rather than the higher-level protocol that happened to trigger it. */
#define U560_VSLEEP_WAKE_SOURCE_CPCOMM       1u
#define U560_VSLEEP_WAKE_SOURCE_VSERIAL_AT   2u
#define U560_VSLEEP_WAKE_SOURCE_VSERIAL_AUX  3u
#define U560_VSLEEP_WAKE_SOURCE_VSERIAL_SYS  4u
#define U560_VSLEEP_WAKE_SOURCE_VIRTIO       5u

/* Message classes are compact IDs only; no packet payload or user data is
 * copied to the profile. */
#define U560_VSLEEP_MSG_ID_SYS_CONTROL       0x00000001u
#define U560_VSLEEP_MSG_ID_VIRTIO_DATA       0x80000001u

void u560_vsleep_profile_init(void);
void u560_vsleep_profile_idle_tick(void);
void u560_vsleep_profile_note_ap2cp_doorbell(uint32_t mask, uint32_t source);
/* Separate from the doorbell counter above: counts only the dedicated A7M3
 * WAKE_PS doorbell bit, i.e. wake requests actually put on the wire. */
void u560_vsleep_profile_note_ap2cm3_wakebit(void);
void u560_vsleep_profile_note_ap2cp_message(uint32_t message_id,
                                             uint32_t bytes,
                                             uint32_t rrc_state);
void u560_vsleep_profile_light_sleep_enter(uint32_t begin_rtc32k);
void u560_vsleep_profile_light_sleep_exit(uint32_t begin_rtc32k,
                                           uint32_t end_rtc32k,
                                           uint32_t runtime_ticks);

#ifdef __cplusplus
}
#endif

#endif /* U560_VSLEEP_PROFILE_H */
