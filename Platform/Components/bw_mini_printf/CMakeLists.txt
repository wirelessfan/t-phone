cmake_minimum_required(VERSION 3.16)

project(rtos_common C)

add_library(rtos_common STATIC
    src/bw_mini_printf.c
)

target_compile_features(rtos_common PUBLIC c_std_99)
