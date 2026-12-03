/***************************************************************************
@(#)Copyright(C)2026,BlueWave Technology Co,. LTD.
File name   : recovery_config.h
Description : Mbed TLS configuration for Recovery.
History:
***************************************************************************/

#ifndef MBEDTLS_RECOVERY_CONFIG_H
#define MBEDTLS_RECOVERY_CONFIG_H

#include <stddef.h>

#define MBEDTLS_CONFIG_VERSION 0x03060000
#define MBEDTLS_HAVE_ASM

#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_CALLOC_MACRO mbedtls_platform_calloc
#define MBEDTLS_PLATFORM_FREE_MACRO   mbedtls_platform_free

void *mbedtls_platform_calloc(size_t n, size_t size);
void mbedtls_platform_free(void *ptr);

#define MBEDTLS_BIGNUM_C
#define MBEDTLS_ECP_C
#define MBEDTLS_ECP_NIST_OPTIM
#define MBEDTLS_ECDSA_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C

#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_MPI_WINDOW_SIZE 1
#define MBEDTLS_ECP_WINDOW_SIZE 2

#endif /* MBEDTLS_RECOVERY_CONFIG_H */
