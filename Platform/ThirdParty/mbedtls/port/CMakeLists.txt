cmake_minimum_required(VERSION 3.16)

project(mbedtls_aic_crypto C)

get_filename_component(MBEDTLS_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

set(MBEDTLS_AIC_LIBRARY_SOURCES
    aes.c
    asn1parse.c
    asn1write.c
    bignum.c
    bignum_core.c
    bignum_mod.c
    bignum_mod_raw.c
    cipher.c
    cipher_wrap.c
    constant_time.c
    ctr_drbg.c
    ecdh.c
    ecdsa.c
    ecp.c
    ecp_curves.c
    entropy.c
    entropy_poll.c
    error.c
    gcm.c
    md.c
    oid.c
    pk.c
    pk_ecc.c
    pk_wrap.c
    pkparse.c
    platform.c
    platform_util.c
    rsa.c
    rsa_alt_helpers.c
    sha256.c
    sha512.c
    ssl_ciphersuites.c
    ssl_client.c
    ssl_msg.c
    ssl_tls.c
    ssl_tls12_client.c
    x509.c
    x509_crt.c
)

set(MBEDTLS_AIC_PORT_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/mbedtls_port_memory.c
    ${CMAKE_CURRENT_LIST_DIR}/mbedtls_port_entropy.c
)

list(TRANSFORM MBEDTLS_AIC_LIBRARY_SOURCES PREPEND "${MBEDTLS_ROOT_DIR}/library/")

add_library(mbedtls_aic_crypto STATIC
    ${MBEDTLS_AIC_LIBRARY_SOURCES}
    ${MBEDTLS_AIC_PORT_SOURCES}
)

target_include_directories(mbedtls_aic_crypto PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${MBEDTLS_ROOT_DIR}/include
    ${FREERTOS_KERNEL_INCLUDES}
    ${FREERTOS_PORT_DIR}
    ${FREERTOS_CONFIG_DIR}
)

target_compile_definitions(mbedtls_aic_crypto PUBLIC
    MBEDTLS_CONFIG_FILE=\"mbedtls/config_aic_min.h\"
)

target_compile_features(mbedtls_aic_crypto PUBLIC c_std_99)
