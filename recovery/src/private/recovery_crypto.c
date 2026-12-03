/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_crypto.c
Description : Firmware digest calculation and signature verification.
History:
***************************************************************************/

#include "recovery_crypto.h"

#include "mbedtls/bignum.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/ecp.h"

#include <string.h>

#define RECOVERY_ECDSA_PUBKEY_LEN 65U
#define RECOVERY_ECDSA_SIG_LEN    64U

void recovery_sha256_init(recovery_sha256_ctx_t *ctx)
{
    mbedtls_sha256_init(ctx);
    (void)mbedtls_sha256_starts(ctx, 0);
}

void recovery_sha256_update(recovery_sha256_ctx_t *ctx, const void *data, uint32_t len)
{
    (void)mbedtls_sha256_update(ctx, (const unsigned char *)data, len);
}

void recovery_sha256_final(recovery_sha256_ctx_t *ctx, uint8_t out[32])
{
    (void)mbedtls_sha256_finish(ctx, out);
    mbedtls_sha256_free(ctx);
}

int recovery_sha256_equal(const uint8_t a[32], const uint8_t b[32])
{
    uint8_t diff = 0U;
    uint32_t i;

    for (i = 0; i < 32U; i++) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0U;
}

int recovery_ecdsa_verify(const uint8_t hash[32], const uint8_t *sig, uint32_t sig_len)
{
    mbedtls_ecp_group grp;
    mbedtls_ecp_point q;
    mbedtls_mpi r;
    mbedtls_mpi s;
    const uint8_t *pub;
    uint32_t pub_len = 0U;
    int ret = -1;

    if ((hash == 0) || (sig == 0) || (sig_len != RECOVERY_ECDSA_SIG_LEN)) {
        return -1;
    }

    pub = recovery_ecdsa_public_key_get(&pub_len);
    if ((pub == 0) || (pub_len != RECOVERY_ECDSA_PUBKEY_LEN) || (pub[0] != 0x04U)) {
        return -1;
    }

    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);

    if (mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) != 0) {
        goto out;
    }
    if (mbedtls_ecp_point_read_binary(&grp, &q, pub, pub_len) != 0) {
        goto out;
    }
    if ((mbedtls_mpi_read_binary(&r, sig, 32U) != 0) ||
        (mbedtls_mpi_read_binary(&s, sig + 32U, 32U) != 0)) {
        goto out;
    }
    if (mbedtls_ecdsa_verify(&grp, hash, 32U, &q, &r, &s) == 0) {
        ret = 0;
    }

out:
    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&q);
    mbedtls_ecp_group_free(&grp);
    return ret;
}

uint32_t recovery_crc32(const void *data, uint32_t len, uint32_t seed)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = seed ^ 0xFFFFFFFFU;
    uint32_t i;

    while (len-- != 0U) {
        crc ^= *p++;
        for (i = 0; i < 8U; i++) {
            uint32_t mask = 0U - (crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }

    return crc ^ 0xFFFFFFFFU;
}
