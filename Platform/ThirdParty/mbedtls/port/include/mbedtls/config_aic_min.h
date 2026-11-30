/**
 * \file config_aic_min.h
 *
 * \brief Trimmed Mbed TLS 3.6.6 configuration for the U560 project.
 *
 * This is the default firmware profile. It keeps the AIC Wi-Fi MPI/ECP
 * requirements, OTA SHA-256, and the project TLS client probe path, while
 * leaving server-side TLS, DTLS, TLS 1.3, PSA, PEM, certificate/key writing
 * and legacy bulk ciphers to the full profile.
 *
 * Current TLS scope:
 * - TLS 1.2 client only
 * - SNI enabled
 * - VERIFY_NONE call path supported by ssl_cli
 * - ECDHE-RSA/ECDHE-ECDSA with AES-GCM/SHA-256 or SHA-384
 */

#ifndef MBEDTLS_CONFIG_AIC_MIN_H
#define MBEDTLS_CONFIG_AIC_MIN_H

#include <stddef.h>

/* Keep compatibility checks aligned with the 3.6 config format. */
#define MBEDTLS_CONFIG_VERSION 0x03060000

/* Cortex-A7 GNU toolchain supports inline asm used by constant-time helpers. */
#define MBEDTLS_HAVE_ASM

/*
 * Route Mbed TLS dynamic allocations to the same FreeRTOS heap used by the
 * rest of the firmware instead of falling back to the C library heap.
 */
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_CALLOC_MACRO mbedtls_platform_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO   mbedtls_platform_free

void *mbedtls_platform_calloc(size_t n, size_t size);
void mbedtls_platform_free(void *ptr);

/* Enable self-test routines for mbedtls_mpi_self_test / mbedtls_ecp_self_test. */
#define MBEDTLS_SELF_TEST

/* Core primitives required by the AIC prebuilt Wi-Fi library and TLS. */
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_ECP_C
#define MBEDTLS_ECDH_C
#define MBEDTLS_ECDSA_C
#define MBEDTLS_ECP_NIST_OPTIM
#define MBEDTLS_RSA_C
#define MBEDTLS_PKCS1_V15

/*
 * Enable the common NIST short Weierstrass curves used by SAE/Dragonfly
 * groups 19/20/21 and common ECDHE certificate/key-exchange paths.
 */
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_DP_SECP384R1_ENABLED
#define MBEDTLS_ECP_DP_SECP521R1_ENABLED

/* Hashes used by OTA integrity checks and the selected TLS 1.2 suites. */
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA512_C
#define MBEDTLS_MD_C

/* TLS client crypto: keep only AES-GCM ECDHE suites in the default profile. */
#define MBEDTLS_AES_C
#define MBEDTLS_GCM_C
#define MBEDTLS_CIPHER_C
#define MBEDTLS_CTR_DRBG_C
#define MBEDTLS_ENTROPY_C
#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT

/* Certificate parsing/public-key support required by ECDHE-RSA/ECDHE-ECDSA. */
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_OID_C
#define MBEDTLS_PK_C
#define MBEDTLS_PK_PARSE_C
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C

/* TLS 1.2 client only. */
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_PROTO_TLS1_2
#define MBEDTLS_SSL_SERVER_NAME_INDICATION
#define MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED
#define MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA_ENABLED
#define MBEDTLS_SSL_CIPHERSUITES                                      \
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,                  \
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,                    \
    MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,                  \
    MBEDTLS_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384

/* Preserve readable ssl_cli error output without pulling debug tracing in. */
#define MBEDTLS_ERROR_C

/*
 * Leave window-size tuning at upstream defaults during initial bring-up.
 * That keeps the first integration conservative; tune after profiling if
 * code size or handshake latency becomes an issue.
 */
/* #define MBEDTLS_MPI_WINDOW_SIZE 1 */
/* #define MBEDTLS_ECP_WINDOW_SIZE 2 */
/* #define MBEDTLS_ECP_FIXED_POINT_OPTIM 0 */

#endif /* MBEDTLS_CONFIG_AIC_MIN_H */
