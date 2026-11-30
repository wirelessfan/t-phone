# 目标平台名称；
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR cortex-a7)

# 说明内核信息；
set(THREADX_ARCH "cortex_a7")
set(THREADX_TOOLCHAIN "gnu")

# 说明硬件平台信息；
set(MCPU_FLAGS "-marm -mcpu=cortex-a7 -mtune=cortex-a7")
set(VFP_FLAGS " -mfpu=neon -D__VFP_FP__ -D__FPU_PRESENT ")
set(FLOAT_ABI "-mfloat-abi=hard")
message(STATUS "**** Hardware platform: ${MCPU_FLAGS} ${VFP_FLAGS} ${FLOAT_ABI}\r\n ****")

set(CMAKE_ASM_FLAGS "${MCPU_FLAGS} ${VFP_FLAGS} -x assembler-with-cpp -fno-pie "  CACHE INTERNAL "asm compiler flags")


include(${CMAKE_CURRENT_LIST_DIR}/arm-none-eabi.cmake)
