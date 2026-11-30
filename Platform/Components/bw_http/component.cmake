if(NOT DEFINED RTOS_PYTHON)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        set(RTOS_PYTHON "${Python3_EXECUTABLE}")
    else()
        find_program(RTOS_PYTHON NAMES python3 python REQUIRED)
    endif()
endif()

set(BW_HTTP_PRIVATE_CA_CERT ${CMAKE_CURRENT_LIST_DIR}/rootCA.crt)
set(BW_HTTP_PUBLIC_CA_CERT ${CMAKE_CURRENT_LIST_DIR}/public_roots.crt)
set(BW_HTTP_CA_GEN_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/tools/gen_bw_http_ca.py)
set(BW_HTTP_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated/bw_http)
set(BW_HTTP_GENERATED_CA_SOURCE ${BW_HTTP_GENERATED_DIR}/bw_http_ca.c)
set(BW_HTTP_CA_GEN_DEPS ${BW_HTTP_PRIVATE_CA_CERT} ${BW_HTTP_CA_GEN_SCRIPT})

if(EXISTS ${BW_HTTP_PUBLIC_CA_CERT})
    list(APPEND BW_HTTP_CA_GEN_DEPS ${BW_HTTP_PUBLIC_CA_CERT})
endif()

set_source_files_properties(${BW_HTTP_GENERATED_CA_SOURCE} PROPERTIES GENERATED TRUE)

add_custom_target(bw_http_generate_ca ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory ${BW_HTTP_GENERATED_DIR}
    COMMAND ${RTOS_PYTHON} ${BW_HTTP_CA_GEN_SCRIPT}
        --input ${BW_HTTP_PRIVATE_CA_CERT}
        --public-input ${BW_HTTP_PUBLIC_CA_CERT}
        --output ${BW_HTTP_GENERATED_CA_SOURCE}
    BYPRODUCTS ${BW_HTTP_GENERATED_CA_SOURCE}
    DEPENDS ${BW_HTTP_CA_GEN_DEPS}
    VERBATIM
)

# Reusable HTTP/HTTPS client component.
set(BW_HTTP_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/bw_http_client.c
    ${BW_HTTP_GENERATED_CA_SOURCE}
)

set(BW_HTTP_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/inc
)
