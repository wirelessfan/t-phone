/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_patch.h
Description : Application of binary firmware patches.
History:
***************************************************************************/

#ifndef RECOVERY_PATCH_H
#define RECOVERY_PATCH_H

#include <stdint.h>

typedef int (*recovery_patch_read_old_t)(uint32_t offset, uint8_t *buf,
                                         uint32_t len, void *ctx);

int recovery_patch_apply(const uint8_t *patch, uint32_t patch_len,
                         uint8_t *out, uint32_t out_cap,
                         uint32_t *out_len,
                         uint32_t old_size,
                         recovery_patch_read_old_t read_old,
                         void *ctx);

#endif /* RECOVERY_PATCH_H */
