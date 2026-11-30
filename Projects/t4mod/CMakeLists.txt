cmake_minimum_required(VERSION 3.18)

project(u560_p1 C ASM)

set(CMAKE_C_STANDARD 99)

set(PRODUCT "evbv1p3_mod" CACHE STRING "t4mod product directory name")
set(T4MOD_MODEL "t4modv2" CACHE STRING "Module hardware model")
if(NOT T4MOD_MODEL MATCHES "^t4modv[24]$")
    message(FATAL_ERROR "Unsupported t4mod model: ${T4MOD_MODEL}")
endif()

option(U560_ENABLE_SDIO "Build SDIO host" OFF)
option(U560_ENABLE_ETHERNET "Build Ethernet driver and netif" OFF)
option(U560_ENABLE_LCD "Build SPI LCD driver" OFF)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
include("${CMAKE_CURRENT_SOURCE_DIR}/${PRODUCT}/product.cmake")
list(REMOVE_ITEM T4MOD_PRODUCT_SOURCES ${T4MOD_PRODUCT_USER_ENTRY} ${T4MOD_PRODUCT_APP_SOURCES})
message(STATUS "Building module: ${PRODUCT} / ${T4MOD_MODEL}")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(RTOS_PYTHON "${Python3_EXECUTABLE}")
include(${REPO_ROOT}/CMake/rtos_common.cmake)
add_compile_options("$<$<COMPILE_LANGUAGE:C>:-fmacro-prefix-map=${REPO_ROOT}/=>")

add_executable(${PROJECT_NAME}.elf ${FREERTOS_KERNEL_SOURCES})
include(cmake/platform.cmake)
include(cmake/image.cmake)
include(cmake/components.cmake)

add_dependencies(${PROJECT_NAME}.elf bw_http_generate_ca)
rtos_add_common_lib(${PROJECT_NAME}.elf)
target_link_libraries(${PROJECT_NAME}.elf PRIVATE
    ${LWIP_LIBRARY} ${U560_MBEDTLS_TARGET} ${T4MOD_PRODUCT_LINK_LIBRARIES} m
)

set(mod_interface ${REPO_ROOT}/Platform/interface)
add_library(u560_interface STATIC
    ${mod_interface}/src/u560_mod.c
    ${mod_interface}/src/u560_services.c
    ${mod_interface}/src/u560_log.c
    ${mod_interface}/src/u560_drivers.c)
foreach(prop INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS)
    get_target_property(value ${PROJECT_NAME}.elf ${prop})
    if(value)
        set_property(TARGET u560_interface PROPERTY ${prop} "${value}")
    endif()
endforeach()
target_include_directories(u560_interface PUBLIC ${mod_interface}/include)
target_compile_definitions(u560_interface PRIVATE
    U560_MOD_SDIO=$<BOOL:${U560_ENABLE_SDIO}>
    U560_MOD_LCD=$<BOOL:${U560_ENABLE_LCD}>)
add_library(u560_vendor_app OBJECT ${T4MOD_PRODUCT_USER_ENTRY} ${T4MOD_PRODUCT_APP_SOURCES})
target_link_libraries(u560_vendor_app PRIVATE u560_interface)
target_sources(${PROJECT_NAME}.elf PRIVATE $<TARGET_OBJECTS:u560_vendor_app>)
target_link_libraries(${PROJECT_NAME}.elf PRIVATE u560_interface)
include(${REPO_ROOT}/CMake/sdk_private.cmake)
u560_sdk_private_libraries("${CMAKE_CURRENT_SOURCE_DIR}")
