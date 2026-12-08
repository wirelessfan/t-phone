ROOT := ..
BUILD_DIR ?= build
PRODUCT ?= evbv1p3_mod
TARGET := updater

# Windows defaults to the bundled mingw toolchain; Linux/CI passes an empty
# ARM_GCC_BIN to use arm-none-eabi-* from PATH.
ARM_GCC_BIN ?= $(ROOT)/tools/gnu_gcc/arm_gcc/mingw/bin
ifeq ($(strip $(ARM_GCC_BIN)),)
  CC      := arm-none-eabi-gcc
  OBJCOPY := arm-none-eabi-objcopy
  SIZE    := arm-none-eabi-size
  AR      := arm-none-eabi-ar
else
  CC      := $(ARM_GCC_BIN)/arm-none-eabi-gcc
  OBJCOPY := $(ARM_GCC_BIN)/arm-none-eabi-objcopy
  SIZE    := $(ARM_GCC_BIN)/arm-none-eabi-size
  AR      := $(ARM_GCC_BIN)/arm-none-eabi-ar
endif
PYTHON ?= python
MKDIR_P := $(PYTHON) -c "import os, sys; os.makedirs(sys.argv[1], exist_ok=True)"
RM_RF := $(PYTHON) -c "import shutil, sys; shutil.rmtree(sys.argv[1], ignore_errors=True)"

CPU_FLAGS := -mcpu=cortex-a7 -mtune=cortex-a7 -mfpu=neon -mfloat-abi=hard
THUMB_FLAGS := $(CPU_FLAGS) -mthumb
CFLAGS := $(THUMB_FLAGS) --specs=nano.specs --specs=nosys.specs -std=gnu99 -O2 -g \
	-Wall -Wno-unused-function -ffunction-sections -fdata-sections -fno-pie \
	-D__CORTEX_A=7 -D__CA_REV=0x0000 -D__FPU_PRESENT=1 -D__GIC_PRESENT=1 \
	-D__TIM_PRESENT=1 -D__L2C_PRESENT=0 -DPL310_DISABLE=1 \
	-DCONFIG_CPTOP_VERSION=0x2 -DGIC_DISTRIBUTOR_BASE=0x65001000 \
	-DGIC_INTERFACE_BASE=0x65002000 -DIRQ_GIC_LINE_COUNT=128 \
	-DU560_AP_DRAM_BASE=0x51700000u -DU560_AP_MEMORY_LAYOUT_HYPERRAM=1 \
	-DU560_RECOVERY_FULL_HYPERRAM=1 \
	-DU560_MEM_SHARE_NO_SLEEP_FLAGS=1 \
	-DU560_DISABLE_DCACHE=0 -DU560_UART_WCLK_SEL=UART_CLK_26M \
	-DU560_UART_CLOCK_HZ_OVERRIDE=26000000u -DU560_IO_PRINTF_NO_RTOS_SYNC=1 \
	-DMBEDTLS_CONFIG_FILE=\"mbedtls/recovery_config.h\" -DBZ_NO_STDIO

# The reset vector table selects its required entry state in cstartup.s.
ASFLAGS := $(THUMB_FLAGS) -x assembler-with-cpp -fno-pie \
	-D__CORTEX_A=7 -D__CA_REV=0x0000 -D__FPU_PRESENT=1 -D__GIC_PRESENT=1 \
	-DU560_AP_MEMORY_LAYOUT_HYPERRAM=1 -DU560_RECOVERY_FULL_HYPERRAM=1

INCLUDES := \
	-Iinclude \
	-I$(ROOT)/Projects/t4mod/$(PRODUCT) \
	-I$(ROOT)/Projects/t4mod/common/main_entry \
	-I$(ROOT)/Projects/t4mod/common/bsp \
	-I$(ROOT)/Platform/Os/FreeRTOS/Source/include \
	-I$(ROOT)/Platform/Os/FreeRTOS/Source/portable/GCC/ARM_CA7 \
	-I$(ROOT)/Platform/Driver/CMSIS/Core_AR/Include \
	-I$(ROOT)/Platform/Driver/Device/U560 \
	-I$(ROOT)/Platform/Driver/Device/U560/inc \
	-I$(ROOT)/Platform/Driver/Device/U560/common \
	-I$(ROOT)/Platform/Driver/Device/U560/gpio/inc \
	-I$(ROOT)/Platform/Driver/Device/U560/spi/inc \
	-I$(ROOT)/Platform/Driver/Device/U560/clk/inc \
	-I$(ROOT)/Platform/Driver/Device/U560/pwr/inc \
	-I$(ROOT)/Platform/ThirdParty/mbedtls/port/include \
	-I$(ROOT)/Platform/ThirdParty/mbedtls/include \
	-Iinclude/bzip2

SRCS := \
	src/recovery_main.c \
	$(BUILD_DIR)/product_ota_key.c \
	src/private/recovery_flash.c \
	src/private/recovery_crypto.c \
	src/private/recovery_lz4.c \
	src/private/recovery_patch.c \
	src/private/recovery_hooks.c \
	src/private/bzip2/bzlib.c \
	src/private/bzip2/decompress.c \
	src/private/bzip2/huffman.c \
	src/private/bzip2/crctable.c \
	src/private/bzip2/randtable.c \
	src/private/bzip2/recovery_bzip2_port.c \
	$(ROOT)/Projects/t4mod/common/main_entry/cstartup.s \
	$(ROOT)/Projects/t4mod/common/bsp/bsp_uart.c \
	$(ROOT)/Projects/t4mod/common/bsp/bsp_gic.c \
	$(ROOT)/Projects/t4mod/common/bsp/bsp_mmu.c \
	$(ROOT)/Projects/t4mod/common/bsp/bsp_cache.c \
	$(ROOT)/Projects/t4mod/common/bsp/irq_ctrl_adapter.c \
	$(ROOT)/Platform/Os/FreeRTOS/Source/tasks.c \
	$(ROOT)/Platform/Os/FreeRTOS/Source/queue.c \
	$(ROOT)/Platform/Os/FreeRTOS/Source/list.c \
	$(ROOT)/Platform/Os/FreeRTOS/Source/portable/MemMang/heap_4.c \
	$(ROOT)/Platform/Os/FreeRTOS/Source/portable/GCC/ARM_CA7/port.c \
	$(ROOT)/Platform/Os/FreeRTOS/Source/portable/GCC/ARM_CA7/portASM.s \
	$(ROOT)/Platform/Components/bw_mini_printf/src/bw_mini_printf.c \
	$(ROOT)/Platform/Driver/Device/U560/common/common.c \
	$(ROOT)/Platform/Driver/Device/U560/clk/src/dw_clk.c \
	$(ROOT)/Platform/Driver/Device/U560/gpio/src/gpio_pad.c \
	$(ROOT)/Platform/Driver/Device/U560/spi/src/spi.c \
	$(ROOT)/Platform/Driver/Device/U560/spi/src/dw_spi.c \
	$(ROOT)/Platform/Driver/Device/U560/spi/src/dw_spi_dev.c \
	$(ROOT)/Platform/Driver/Device/U560/spi/src/dw_spi_xfer.c \
	$(ROOT)/Platform/Driver/Device/U560/spi/src/spi_nor_flash.c \
	$(ROOT)/Platform/Driver/Device/U560/pwr/src/soc_reset.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/sha256.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/ecdsa.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/ecp.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/ecp_curves.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/bignum.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/bignum_core.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/constant_time.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/asn1parse.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/asn1write.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/library/platform_util.c \
	$(ROOT)/Platform/ThirdParty/mbedtls/port/mbedtls_port_memory.c

VPATH := $(sort $(dir $(SRCS)))
PRIVATE_LIST := $(ROOT)/sdk/private_lib_list.txt
LIB_DIR := $(BUILD_DIR)
ifneq ($(wildcard $(ROOT)/CMake/sdk_version.cmake),)
  LIB_DIR := $(ROOT)/Projects/t4mod/$(PRODUCT)/lib
  PRIVATE_LIST := $(LIB_DIR)/private_dirs.txt
endif
PRIVATE_DIRS := $(subst \,/,$(file <$(PRIVATE_LIST)))
private_sources = $(filter $(patsubst recovery/%,%,$(1))/% $(ROOT)/$(1)/%,$(filter %.c,$(SRCS)))
private_archive = $(LIB_DIR)/librecovery_$(subst /,_,$(1)).a
objects = $(addprefix $(BUILD_DIR)/,$(notdir $(1:.c=.o)))
PRIVATE_GROUPS := $(foreach d,$(PRIVATE_DIRS),$(if $(call private_sources,$(d)),$(d)))
PRIVATE_LIBS := $(foreach d,$(PRIVATE_GROUPS),$(call private_archive,$(d)))
PRIVATE_SRCS := $(foreach d,$(PRIVATE_GROUPS),$(call private_sources,$(d)))

ifeq ($(wildcard $(ROOT)/CMake/sdk_version.cmake),)
define private_rule
$(call private_archive,$(1)): $(call objects,$(call private_sources,$(1))) Makefile $(PRIVATE_LIST)
	$$(PYTHON) -c "from pathlib import Path; import sys; Path(sys.argv[1]).unlink(missing_ok=True)" "$$@"
	$$(AR) rcs $$@ $$(filter %.o,$$^)
endef
$(foreach d,$(PRIVATE_GROUPS),$(eval $(call private_rule,$(d))))
endif
SRCS := $(filter-out $(PRIVATE_SRCS),$(SRCS))
OBJS := $(addprefix $(BUILD_DIR)/,$(notdir $(SRCS)))
OBJS := $(patsubst %.c,%.o,$(patsubst %.s,%.o,$(OBJS)))
DEPS := $(OBJS:.o=.d)
ifeq ($(wildcard $(ROOT)/CMake/sdk_version.cmake),)
  DEPS += $(patsubst %.o,%.d,$(call objects,$(PRIVATE_SRCS)))
endif

ELF := $(BUILD_DIR)/$(TARGET).elf
BIN := $(BUILD_DIR)/$(TARGET).bin
IMAGE := $(BUILD_DIR)/$(TARGET)_image.bin
MAP := $(BUILD_DIR)/$(TARGET).map

.PHONY: all clean
.DEFAULT_GOAL := all

all: $(IMAGE)

$(BUILD_DIR)/product_ota_key.c: $(ROOT)/Projects/t4mod/$(PRODUCT)/ota_public.pem gen_recovery_public_key.py
	@$(MKDIR_P) $(BUILD_DIR)
	$(PYTHON) gen_recovery_public_key.py --input $< --output $@

$(IMAGE): $(BIN)
	$(PYTHON) $(ROOT)/tools/pack_boot_header.py --input $< --output $@ --header-size 32 --align 16 --max-size 0x40000

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@
	$(SIZE) $<

$(ELF): $(OBJS) $(PRIVATE_LIBS) recovery_hyperram.lds $(PRIVATE_LIST)
	$(CC) $(THUMB_FLAGS) --specs=nano.specs --specs=nosys.specs -nostartfiles \
		-Wl,--gc-sections -Wl,--build-id=none -Wl,-Map,$(MAP) \
		-T recovery_hyperram.lds -o $@ $(OBJS) -Wl,--whole-archive $(PRIVATE_LIBS) -Wl,--no-whole-archive

$(BUILD_DIR)/%.o: %.c Makefile
	@$(MKDIR_P) "$(dir $@)"
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@

$(BUILD_DIR)/%.o: %.s Makefile
	@$(MKDIR_P) "$(dir $@)"
	$(CC) $(ASFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@

clean:
	@$(RM_RF) "$(BUILD_DIR)"

-include $(DEPS)
