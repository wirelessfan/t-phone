string(TIMESTAMP AP_BUILD_TIME "%Y-%m-%d %H:%M:%S")
find_package(Git QUIET)
set(AP_GIT_VERSION "unknown")
if(EXISTS "${REPO_ROOT}/CMake/sdk_version.cmake")
    include("${REPO_ROOT}/CMake/sdk_version.cmake")
elseif(GIT_FOUND AND EXISTS "${REPO_ROOT}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${REPO_ROOT}" rev-parse --short=12 HEAD
        OUTPUT_VARIABLE AP_GIT_HASH
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE AP_GIT_HASH_RESULT
    )
    if(AP_GIT_HASH_RESULT EQUAL 0 AND NOT AP_GIT_HASH STREQUAL "")
        set(AP_GIT_VERSION "${AP_GIT_HASH}")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${REPO_ROOT}" log -1 --format=%ci HEAD
            OUTPUT_VARIABLE AP_GIT_COMMIT_TIME
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
            RESULT_VARIABLE AP_GIT_COMMIT_TIME_RESULT
        )
        string(LENGTH "${AP_GIT_COMMIT_TIME}" AP_GIT_COMMIT_TIME_LENGTH)
        if(AP_GIT_COMMIT_TIME_RESULT EQUAL 0 AND AP_GIT_COMMIT_TIME_LENGTH GREATER_EQUAL 19)
            string(SUBSTRING "${AP_GIT_COMMIT_TIME}" 0 19 AP_BUILD_TIME)
        endif()
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" -C "${REPO_ROOT}" diff --quiet --ignore-submodules HEAD
            RESULT_VARIABLE AP_GIT_DIRTY_RESULT
            OUTPUT_QUIET
            ERROR_QUIET
        )
        if(AP_GIT_DIRTY_RESULT EQUAL 1)
            set(AP_GIT_VERSION "${AP_GIT_VERSION}-dirty")
        endif()
    endif()
endif()
set(AP_VERSION_FILE "${REPO_ROOT}/apversion.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AP_VERSION_FILE}")
if(EXISTS "${AP_VERSION_FILE}")
    file(STRINGS "${AP_VERSION_FILE}" AP_VERSION LIMIT_COUNT 1 ENCODING UTF-8)
    string(STRIP "${AP_VERSION}" AP_VERSION)
endif()
if(NOT AP_VERSION)
    message(FATAL_ERROR "AP version file is empty or missing: ${AP_VERSION_FILE}")
endif()
set(U560_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${U560_GEN_DIR}")
set(AP_IMAGE_VERSION "${AP_VERSION}")
if(AP_GIT_VERSION MATCHES "^([0-9a-f]+)(-dirty)?$")
    string(APPEND AP_IMAGE_VERSION "_${CMAKE_MATCH_1}")
endif()
file(GENERATE OUTPUT "${U560_GEN_DIR}/apversion.txt" CONTENT "${AP_IMAGE_VERSION}\n")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry/ap_version_autogen.h.in ${U560_GEN_DIR}/ap_version_autogen.h @ONLY)

target_link_options(${PROJECT_NAME}.elf PRIVATE
    -T ${CMAKE_CURRENT_SOURCE_DIR}/common/main_entry/u560_t4_ca7_hyperram.lds
    -nostartfiles
    -Wl,-Map,${PROJECT_NAME}.map
    -Wl,--gc-sections
    -Wl,--build-id=none
)

add_custom_command(
    TARGET ${PROJECT_NAME}.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${PROJECT_NAME}.elf> ${CMAKE_CURRENT_BINARY_DIR}/rtos.bin
    COMMAND ${RTOS_PYTHON} ${REPO_ROOT}/tools/t4mod/mem_map_csv.py
        --map ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.map
        --out ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}_mem_usage.csv
    COMMAND ${RTOS_PYTHON} ${REPO_ROOT}/tools/t4mod/mem_layout_check.py
        --map ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}.map
        --bss-limit 0x51C43000
        --dma-limit 0x51E3BC00
    COMMAND ${RTOS_PYTHON} ${REPO_ROOT}/tools/pack_boot_header.py
        --input ${CMAKE_CURRENT_BINARY_DIR}/rtos.bin
        --output ${CMAKE_CURRENT_BINARY_DIR}/ap_kernel.bin
        --header-size 32
        --align 16
        --max-size 0x280000
    COMMENT "Generating rtos.bin and ap_kernel.bin"
    VERBATIM
)
