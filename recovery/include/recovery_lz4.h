#ifndef RECOVERY_LZ4_H
#define RECOVERY_LZ4_H

#include <stdint.h>

int recovery_lz4_decompress_safe(const uint8_t *src, uint32_t src_len,
                                 uint8_t *dst, uint32_t dst_cap);
int recovery_lz4_compress_default(const uint8_t *src, uint32_t src_len,
                                  uint8_t *dst, uint32_t dst_cap);

#endif /* RECOVERY_LZ4_H */
