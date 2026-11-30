# 编译链类型；
set(CMAKE_C_COMPILER    arm-none-eabi-gcc)
set(CMAKE_CXX_COMPILER  arm-none-eabi-g++)
set(AS                  arm-none-eabi-as)
set(AR                  arm-none-eabi-ar)
set(OBJCOPY             arm-none-eabi-objcopy)
set(OBJDUMP             arm-none-eabi-objdump)
set(SIZE                arm-none-eabi-size)

# 语言版本；
set(CMAKE_C_STANDARD    99)
set(CMAKE_CXX_STANDARD  17)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# this makes the test compiles use static library option so that we don't need to pre-set linker flags and scripts
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# 定义编译器参数；
set(CFCOMMON "${MCPU_FLAGS} ${VFP_FLAGS} ${FLOAT_ABI} --specs=nano.specs --specs=nosys.specs -Wall -fmessage-length=0 -ffunction-sections -fdata-sections")
set(CFRELEASE "-O2")
set(CFDEBUG "-O2 -g")

# 定义调试模式编译参数；
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS} ${CFDEBUG} ${CFCOMMON}")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS} ${CFDEBUG} ${CFCOMMON} -fno-exceptions")
set(CMAKE_ASM_FLAGS_DEBUG "${COMMON_COMPILE_FLAGS} -x assembler-with-cpp")

# 定义发行模式编译参数；
set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS} ${CFRELEASE} ${CFCOMMON}")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS} ${CFRELEASE} ${CFCOMMON} -fno-exceptions")
set(CMAKE_ASM_FLAGS_RELEASE "${COMMON_COMPILE_FLAGS} -x assembler-with-cpp")
