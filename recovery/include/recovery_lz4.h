/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_lz4.h
Description : LZ4 block compression and decompression for Recovery.
History:
***************************************************************************/

#ifndef RECOVERY_LZ4_H
#define RECOVERY_LZ4_H

#include <stdint.h>

int recovery_lz4_decompress_safe(const uint8_t *src, uint32_t src_len,
                                 uint8_t *dst, uint32_t dst_cap);
int recovery_lz4_compress_default(const uint8_t *src, uint32_t src_len,
                                  uint8_t *dst, uint32_t dst_cap);

#endif /* RECOVERY_LZ4_H */
