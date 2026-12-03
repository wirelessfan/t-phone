/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_crypto.h
Description : Firmware digest calculation and signature verification.
History:
***************************************************************************/

#ifndef RECOVERY_CRYPTO_H
#define RECOVERY_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#include "mbedtls/sha256.h"

typedef mbedtls_sha256_context recovery_sha256_ctx_t;

const uint8_t *recovery_ecdsa_public_key_get( uint32_t *len );
void recovery_sha256_init(recovery_sha256_ctx_t *ctx);
void recovery_sha256_update(recovery_sha256_ctx_t *ctx, const void *data, uint32_t len);
void recovery_sha256_final(recovery_sha256_ctx_t *ctx, uint8_t out[32]);
int recovery_sha256_equal(const uint8_t a[32], const uint8_t b[32]);
int recovery_ecdsa_verify(const uint8_t hash[32], const uint8_t *sig, uint32_t sig_len);
uint32_t recovery_crc32(const void *data, uint32_t len, uint32_t seed);

#endif /* RECOVERY_CRYPTO_H */
