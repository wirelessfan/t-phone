/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : tphone_keys.h
Description : Shared keycode definitions for U560 T-Phone & QEMU virtual panel.
***************************************************************************/
#ifndef TPHONE_KEYS_H
#define TPHONE_KEYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Printable DTMF keys match ASCII directly. */
#define TPHONE_KEY_0         ((uint16_t)'0')
#define TPHONE_KEY_1         ((uint16_t)'1')
#define TPHONE_KEY_2         ((uint16_t)'2')
#define TPHONE_KEY_3         ((uint16_t)'3')
#define TPHONE_KEY_4         ((uint16_t)'4')
#define TPHONE_KEY_5         ((uint16_t)'5')
#define TPHONE_KEY_6         ((uint16_t)'6')
#define TPHONE_KEY_7         ((uint16_t)'7')
#define TPHONE_KEY_8         ((uint16_t)'8')
#define TPHONE_KEY_9         ((uint16_t)'9')
#define TPHONE_KEY_STAR      ((uint16_t)'*')
#define TPHONE_KEY_HASH      ((uint16_t)'#')

/* Navigation & softkeys */
#define TPHONE_KEY_UP        0x0001u
#define TPHONE_KEY_DOWN      0x0002u
#define TPHONE_KEY_LEFT      0x0003u
#define TPHONE_KEY_RIGHT     0x0004u
#define TPHONE_KEY_OK        0x0005u
#define TPHONE_KEY_LSK       0x0006u
#define TPHONE_KEY_RSK       0x0007u
#define TPHONE_KEY_BACK      0x0008u

/* Telephony & FWP dedicated keys */
#define TPHONE_KEY_CALL      0x0010u
#define TPHONE_KEY_HANGUP    0x0011u
#define TPHONE_KEY_HANDSFREE 0x0012u
#define TPHONE_KEY_MUTE      0x0013u
#define TPHONE_KEY_VOL_UP    0x0014u
#define TPHONE_KEY_VOL_DN    0x0015u
#define TPHONE_KEY_SOS       0x0016u
#define TPHONE_KEY_M1        0x0017u
#define TPHONE_KEY_M2        0x0018u
#define TPHONE_KEY_M3        0x0019u
#define TPHONE_KEY_WIFI_ON   0x001Au
#define TPHONE_KEY_WIFI_OFF  0x001Bu

/* Handset hook-switch toggle */
#define TPHONE_KEY_HOOK      0x0020u

/* Host simulator triggers (M2 testing) */
#define TPHONE_KEY_SIM_INCOMING 0x00F0u
#define TPHONE_KEY_SIM_SMS_RX   0x00F1u

const char *tphone_key_name(uint16_t keycode);

#ifdef __cplusplus
}
#endif

#endif /* TPHONE_KEYS_H */
