#
# File: Makefile
# Author: ylyamin
#

# Variables
VERSION_GIT=$(shell if [ -d .git ]; then git describe --tags 2> /dev/null; fi)
TOOLCHAIN_INSTALL_DIR ?= $(shell pwd)/toolchain
DEBUGGER_INSTALL_DIR ?= $(shell pwd)/debugger
TARGET_NAME = allwinner_d1_hal
BUILD_DIR = build
SRC_DIR = src
SD_MOUNT = /dev/sdc

.DEFAULT_GOAL := all

# Board configuration (Linux-like): CONFIG_xxx=y in src/config.mk,
# exported to C code as $(BUILD_DIR)/autoconf.h (#define CONFIG_xxx 1)
CONFIG_MK  = $(SRC_DIR)/config.mk
AUTOCONF_H = $(BUILD_DIR)/autoconf.h
include $(CONFIG_MK)

# All CONFIG_xxx variables set to y
AUTOCONF_DEFS := $(sort $(foreach v,$(filter CONFIG_%,$(.VARIABLES)),$(if $(filter y,$($(v))),$(v))))

ifeq ($(CONFIG_PLATFORM_DEVTERM),y)
SD_IMAGE = image/devterm_sd_image.img
else ifeq ($(CONFIG_PLATFORM_UCONSOLE),y)
SD_IMAGE = image/uconsole_sd_image.img
else
SD_IMAGE = image/sipeed_sd_image.img
endif

# Check if verbosity is ON (v=1) for build process
CMD_PREFIX_DEFAULT := @
ifeq ($(v), 1)
	CMD_PREFIX :=
else
	CMD_PREFIX := $(CMD_PREFIX_DEFAULT)
endif

# Sources
SRC +=	$(SRC_DIR)/board_start.c
SRC +=	$(SRC_DIR)/board_start.s
INC +=	$(SRC_DIR)
INC +=	$(BUILD_DIR)

include $(SRC_DIR)/application/Makefile
include $(SRC_DIR)/components/Makefile
include $(SRC_DIR)/drivers/Makefile
include $(SRC_DIR)/awh_f133/Makefile
include $(SRC_DIR)/awh_lib/Makefile
include $(SRC_DIR)/external/Makefile

# Conditional sources: SRC-$(CONFIG_xxx) += file.c
SRC +=	$(SRC-y)

#Toolcahin
XFEL_DIR = $(TOOLCHAIN_INSTALL_DIR)/xfel
T_HEAD_DEBUGSERVER_DIR = $(TOOLCHAIN_INSTALL_DIR)/T-HEAD_DebugServer
XUANTIE_900_GCC_ELF_NEWLIB_DIR = $(TOOLCHAIN_INSTALL_DIR)/Xuantie-900-gcc-elf-newlib-x86_64-V2.8.1
XPACK_RISCV_NONE_ELF_GCC_DIR = $(TOOLCHAIN_INSTALL_DIR)/xpack-riscv-none-elf-gcc-14.2.0-2
RISCV_MUSLEABI_GCC_DIR = $(TOOLCHAIN_INSTALL_DIR)/riscv64-linux-musleabi_for_x86_64-pc-linux-gnu
RISCV_GLIB_GCC_THEAD_DIR = $(TOOLCHAIN_INSTALL_DIR)/riscv64-glibc-gcc-thead_20200702

T_HEAD_DEBUGSERVER_BIN = $(T_HEAD_DEBUGSERVER_DIR)/DebugServerConsole.elf
XUANTIE_900_GCC_ELF_NEWLIB_BIN = $(XUANTIE_900_GCC_ELF_NEWLIB_DIR)/bin/riscv64-unknown-elf-
XPACK_RISCV_NONE_ELF_GCC_BIN = $(XPACK_RISCV_NONE_ELF_GCC_DIR)/bin/riscv-none-elf-
RISCV_MUSLEABI_GCC_BIN = $(RISCV_MUSLEABI_GCC_DIR)/bin/riscv64-unknown-linux-musl-
RISCV_GLIB_GCC_THEAD_BIN = $(RISCV_GLIB_GCC_THEAD_DIR)/bin/riscv64-unknown-linux-gnu-

$(XFEL_DIR):
	@echo XFEL INSTALL
	$(CMD_PREFIX)git clone https://github.com/xboot/xfel $(XFEL_DIR)
	$(CMD_PREFIX)cd $(XFEL_DIR) && make && sudo make install

$(XFEL_DIR)-remove:
	@echo XFEL REMOVE
	$(CMD_PREFIX)rm -rf $(XFEL_DIR)

$(T_HEAD_DEBUGSERVER_DIR):
	@echo T_HEAD_DEBUGSERVER INSTALL
	$(CMD_PREFIX)wget -P $(TOOLCHAIN_INSTALL_DIR) https://occ-oss-prod.oss-cn-hangzhou.aliyuncs.com/resource//1666331533949/T-Head-DebugServer-linux-x86_64-V5.16.5-20221021.sh.tar.gz
	$(CMD_PREFIX)tar -C $(TOOLCHAIN_INSTALL_DIR) -xvzf $(TOOLCHAIN_INSTALL_DIR)/T-Head-DebugServer-linux-x86_64-V5.16.5-20221021.sh.tar.gz 
	$(CMD_PREFIX)cd $(TOOLCHAIN_INSTALL_DIR) && sudo $(TOOLCHAIN_INSTALL_DIR)/T-Head-DebugServer-linux-x86_64-V5.16.5-20221021.sh -i

$(T_HEAD_DEBUGSERVER_DIR)-remove:
	@echo T_HEAD_DEBUGSERVER REMOVE
	$(CMD_PREFIX)rm -rf $(TOOLCHAIN_INSTALL_DIR)/T-Head-DebugServer*
	$(CMD_PREFIX)sudo rm -rf $(TOOLCHAIN_INSTALL_DIR)/T-HEAD_DebugServer*

#$(XUANTIE_900_GCC_ELF_NEWLIB_DIR):
#	@echo XUANTIE_900_GCC_ELF_NEWLIB INSTALL
#	$(CMD_PREFIX)wget -P $(TOOLCHAIN_INSTALL_DIR) https://occ-oss-prod.oss-cn-hangzhou.aliyuncs.com/resource//1705395512373/Xuantie-900-gcc-elf-newlib-x86_64-V2.8.1-20240115.tar.gz
#	$(CMD_PREFIX)tar -C $(TOOLCHAIN_INSTALL_DIR) -xvzf $(TOOLCHAIN_INSTALL_DIR)/Xuantie-900-gcc-elf-newlib-x86_64-V2.8.1-20240115.tar.gz

#$(XUANTIE_900_GCC_ELF_NEWLIB_DIR)-remove:
#	@echo XUANTIE_900_GCC_ELF_NEWLIB REMOVE
#	$(CMD_PREFIX)rm -rf $(TOOLCHAIN_INSTALL_DIR)/Xuantie-900-gcc-elf-newlib-x86_64-V2.8.1*

$(XPACK_RISCV_NONE_ELF_GCC_DIR):
	@echo XPACK_RISCV_NONE_ELF_GCC INSTALL
	$(CMD_PREFIX)wget -P $(TOOLCHAIN_INSTALL_DIR) https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v14.2.0-2/xpack-riscv-none-elf-gcc-14.2.0-2-linux-x64.tar.gz
	$(CMD_PREFIX)tar -C $(TOOLCHAIN_INSTALL_DIR) -xvzf $(TOOLCHAIN_INSTALL_DIR)/xpack-riscv-none-elf-gcc-14.2.0-2-linux-x64.tar.gz

$(XPACK_RISCV_NONE_ELF_GCC_DIR)-remove:
	@echo XPACK_RISCV_NONE_ELF_GCC REMOVE
	$(CMD_PREFIX)rm -rf $(TOOLCHAIN_INSTALL_DIR)/xpack-riscv-none-elf-gcc-14.2.0-2

toolchain: $(XFEL_DIR) $(T_HEAD_DEBUGSERVER_DIR) $(XPACK_RISCV_NONE_ELF_GCC_DIR)

toolchain-remove: $(XFEL_DIR)-remove $(T_HEAD_DEBUGSERVER_DIR)-remove $(XPACK_RISCV_NONE_ELF_GCC_DIR)-remove

#Debugger
$(DEBUGGER_INSTALL_DIR)/blisp:
	$(CMD_PREFIX)wget -P $(DEBUGGER_INSTALL_DIR) https://github.com/bouffalolab/bouffalo_sdk/blob/master/tools/cklink_firmware/bl702_cklink_whole_img_v2.2.bin
	$(CMD_PREFIX)wget -P $(DEBUGGER_INSTALL_DIR) https://github.com/pine64/blisp/releases/download/v0.0.4/blisp-linux-x86_64-v0.0.4.zip
	$(CMD_PREFIX)unzip $(DEBUGGER_INSTALL_DIR)/blisp-linux-x86_64-v0.0.4.zip -d $(DEBUGGER_INSTALL_DIR)

debug-burn: $(DEBUGGER_INSTALL_DIR)/blisp
	@echo DEBUGGER BURN
	@echo "Press and hold the boot pin then plug the usb in the computer to go to the boot mode."
	$(CMD_PREFIX)sudo $(DEBUGGER_INSTALL_DIR)/blisp iot -c bl70x --reset -s $(DEBUGGER_INSTALL_DIR)/bl702_cklink_whole_img_v2.2.bin -l 0x0

# Compile
CROSS_COMPILE = $(XPACK_RISCV_NONE_ELF_GCC_BIN)
AS = ${CROSS_COMPILE}gcc
CC = ${CROSS_COMPILE}gcc
LD = ${CROSS_COMPILE}gcc
GDB = ${CROSS_COMPILE}gdb
OBJCOPY = ${CROSS_COMPILE}objcopy
OBDUMP = ${CROSS_COMPILE}objdump
SIZE = ${CROSS_COMPILE}size

#DEVICE = -march=rv64gcv0p7_xtheadc -mabi=lp64d -mtune=c906 -mcmodel=medlow  
#DEVICE = -march=rv64imafdc -mabi=lp64 -mcmodel=medany
DEVICE = -march=rv64imafd_zicsr -mabi=lp64d -mcmodel=medany

VARS   = -D VERSION_GIT=\"$(VERSION_GIT)\"
CFLAGS = $(DEVICE) -fno-stack-protector -fno-common -ffunction-sections -fdata-sections -fstrict-volatile-bitfields -fdiagnostics-color=always -Wno-cpp -Wno-int-conversion $(VARS) 
AFLAGS = $(DEVICE) -x assembler-with-cpp $(VARS)																					
LFLAGS = $(DEVICE) -Wl,--gc-sections,--cref,-Map=$(BUILD_DIR)/$(TARGET_NAME).map,--print-memory-usage -T $(SRC_DIR)/link_app.ld -static $(VARS)

# CONFIG_NO_LIBC=y: -nostdlib drops crt*, libc, libgloss and libgcc,
# -nostdinc drops toolchain headers (newlib and gcc's own), standard
# headers come from src/libc/include,
# -ffreestanding: no hosted libc assumed (implies -fno-builtin).
# If moving to -O2, build mem*/str* files with -fno-tree-loop-distribute-patterns
# so gcc does not turn their loops into calls to themselves.
ifeq ($(CONFIG_NO_LIBC),y)
LIBC_INC = -nostdinc -isystem $(SRC_DIR)/libc/include
LIBC_LFLAGS = -nostdlib
CFLAGS += -ffreestanding $(LIBC_INC)
AFLAGS += $(LIBC_INC)
else
LIBC_LFLAGS = -nostartfiles
endif
LFLAGS += $(LIBC_LFLAGS)

#CFLAGS +=  -O0 -ggdb
#AFLAGS +=  -ggdb

# Sources
OBJS = $(SRC:%=$(BUILD_DIR)/%.o)
DEPS = $(OBJS:.o=.d)

# Includes
INC_FLAGS = $(addprefix -I,$(INC))
INC_FLAGS += -MMD -MP

# Targets

$(AUTOCONF_H): $(CONFIG_MK)
	@echo GEN $@
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)printf '%s\n' '/* Generated from $(CONFIG_MK), do not edit */' \
		$(foreach v,$(AUTOCONF_DEFS),'#define $(v) 1') > $@

$(BUILD_DIR)/%.c.o: %.c | $(AUTOCONF_H)
	@echo CC $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(CC) $(INC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.s.o: %.s | $(AUTOCONF_H)
	@echo AS $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(AS) $(INC_FLAGS) $(AFLAGS) -c $< -o $@

$(BUILD_DIR)/%.S.o: %.S | $(AUTOCONF_H)
	@echo AS $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(AS) $(INC_FLAGS) $(AFLAGS) -c $< -o $@

$(BUILD_DIR)/$(TARGET_NAME).bin: $(OBJS) $(SRC_DIR)/link_app.ld
	@echo CONFIG: $(AUTOCONF_DEFS)
	@echo LD $(BUILD_DIR)/$(TARGET_NAME).elf
	$(CMD_PREFIX)${LD} -o $(BUILD_DIR)/$(TARGET_NAME).elf ${LFLAGS} $(OBJS)
	$(CMD_PREFIX)${OBJCOPY} -O binary -S $(BUILD_DIR)/$(TARGET_NAME).elf $(BUILD_DIR)/$(TARGET_NAME).bin

all: $(BUILD_DIR)/$(TARGET_NAME).bin

# Bootloader: replaces Allwinner boot0, runs from SRAM, inits DRAM, loads the
# application from SD. Same startup/board init as the application, built with
# -DBOOTLOADER and its own linker script; mksunxiboot adds the eGON header.
# Same BUILD_DIR as the application: shared sources are compiled twice with
# different flags, so bootloader objects are named *.boot.o (x.c.boot.o).
BOOT_NAME      = bootloader
BOOT_EGON      = $(BUILD_DIR)/$(BOOT_NAME)_egon.bin
MKSUNXIBOOT    = $(BUILD_DIR)/mksunxiboot
HOSTCC        ?= gcc

include $(SRC_DIR)/bootloader/Makefile

BOOT_OBJS   = $(BOOT_SRC:%=$(BUILD_DIR)/%.boot.o)
BOOT_DEPS   = $(BOOT_OBJS:.o=.d)
BOOT_OPT   ?= -Os
BOOT_CFLAGS = $(CFLAGS) $(BOOT_OPT) -fno-tree-loop-distribute-patterns -DBOOTLOADER
BOOT_AFLAGS = $(AFLAGS) -DBOOTLOADER
BOOT_LFLAGS = $(DEVICE) -Wl,--gc-sections,-Map=$(BUILD_DIR)/$(BOOT_NAME).map,--print-memory-usage \
              -T $(SRC_DIR)/link_boot.ld -static $(LIBC_LFLAGS)

$(BUILD_DIR)/%.c.boot.o: %.c | $(AUTOCONF_H)
	@echo CC $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(CC) $(INC_FLAGS) $(BOOT_CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.s.boot.o: %.s | $(AUTOCONF_H)
	@echo AS $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(AS) $(INC_FLAGS) $(BOOT_AFLAGS) -c $< -o $@

$(BUILD_DIR)/$(BOOT_NAME).bin: $(BOOT_OBJS) $(SRC_DIR)/link_boot.ld
	@echo LD $(BUILD_DIR)/$(BOOT_NAME).elf
	$(CMD_PREFIX)${LD} -o $(BUILD_DIR)/$(BOOT_NAME).elf $(BOOT_LFLAGS) $(BOOT_OBJS)
	$(CMD_PREFIX)${OBJCOPY} -O binary -S $(BUILD_DIR)/$(BOOT_NAME).elf $@

$(MKSUNXIBOOT): $(SRC_DIR)/bootloader/mksunxiboot.c
	@echo HOSTCC $@
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(HOSTCC) -O2 -o $@ $<

$(BOOT_EGON): $(BUILD_DIR)/$(BOOT_NAME).bin $(MKSUNXIBOOT)
	@echo EGON $@
	$(CMD_PREFIX)$(MKSUNXIBOOT) $< $@

boot: $(BOOT_EGON)

boot-clean:
	@echo REMOVE bootloader objects
	$(CMD_PREFIX)rm -f $(BOOT_OBJS) $(BOOT_DEPS) $(BUILD_DIR)/$(BOOT_NAME).* $(BOOT_EGON)

dis: $(BUILD_DIR)/$(TARGET_NAME).bin
	@echo DISASSEMBLY $(BUILD_DIR)/$(TARGET_NAME).asm
	$(CMD_PREFIX)${OBDUMP} -D -S $(BUILD_DIR)/$(TARGET_NAME).elf > $(BUILD_DIR)/$(TARGET_NAME).asm

clean:
	@echo REMOVE $(BUILD_DIR)/
	$(CMD_PREFIX)rm -rf $(BUILD_DIR)/*

flash:
	@echo FLASH $(BUILD_DIR)/$(TARGET_NAME).bin
	$(CMD_PREFIX)xfel ddr d1
	$(CMD_PREFIX)xfel write 0x40000000 $(BUILD_DIR)/$(TARGET_NAME).bin
	$(CMD_PREFIX)xfel exec 0x40000000

debug:
	@echo DEBUG $(SRC_DIR)/.gdbinit
	xfel ddr d1
	xfel jtag
	$(T_HEAD_DEBUGSERVER_BIN)&
	$(GDB) -x $(SRC_DIR)/.gdbinit

submodules:
	@echo SUBMODULES
	git submodule update --init

#SD card: bootloader at 128 KB (BROM), raw application image at sector 32800
# (16400 KB, header from board_start.s)
$(SD_IMAGE): all boot
	@echo SD $(SD_IMAGE)
	$(CMD_PREFIX)dd if=$(BOOT_EGON) of=$(SD_IMAGE) bs=8192 seek=16
	$(CMD_PREFIX)dd if=$(BUILD_DIR)/$(TARGET_NAME).bin of=$(SD_IMAGE) bs=512 seek=32800

sd: $(SD_IMAGE)

sd-burn:
	@echo SD BURN
	$(CMD_PREFIX)sudo dd if=$(SD_IMAGE) of=$(SD_MOUNT)

sd-clean:
	@echo REMOVE $(SD_IMAGE)
	$(CMD_PREFIX)rm -rf $(SD_IMAGE)

-include $(DEPS)
-include $(BOOT_DEPS)

.PHONY: all clean boot boot-clean