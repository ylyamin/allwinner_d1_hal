# SPDX-License-Identifier: GPL-3.0-or-later
# File: Makefile
# Author: ylyamin

# Variables
VERSION_GIT=$(shell if [ -d .git ]; then git describe --tags 2> /dev/null; fi)
TOOLCHAIN_INSTALL_DIR ?= $(shell pwd)/toolchain
DEBUGGER_INSTALL_DIR ?= $(shell pwd)/debugger
TARGET_NAME = allwinner_d1_hal
BUILD_DIR = build
SRC_DIR = src
SD_MOUNT = /dev/sdc

.DEFAULT_GOAL := all

# Board configuration: src/config.mk -> autoconf.h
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

#Toolchain
XFEL_DIR = $(TOOLCHAIN_INSTALL_DIR)/xfel
T_HEAD_DEBUGSERVER_DIR = $(TOOLCHAIN_INSTALL_DIR)/T-HEAD_DebugServer
XPACK_RISCV_NONE_ELF_GCC_DIR = $(TOOLCHAIN_INSTALL_DIR)/xpack-riscv-none-elf-gcc-14.2.0-2

T_HEAD_DEBUGSERVER_BIN = $(T_HEAD_DEBUGSERVER_DIR)/DebugServerConsole.elf
XPACK_RISCV_NONE_ELF_GCC_BIN = $(XPACK_RISCV_NONE_ELF_GCC_DIR)/bin/riscv-none-elf-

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
DEVICE = -march=rv64imafd_zicsr -mabi=lp64d -mcmodel=medany
VARS   = -D VERSION_GIT=\"$(VERSION_GIT)\"
CFLAGS = $(DEVICE) -fno-stack-protector -fno-common -ffunction-sections -fdata-sections -fstrict-volatile-bitfields -fdiagnostics-color=always -Wall -Wno-cpp $(VARS) 
AFLAGS = $(DEVICE) -x assembler-with-cpp $(VARS)																					
LFLAGS = $(DEVICE) -Wl,--gc-sections,--cref,-Map=$(BUILD_DIR)/$(TARGET_NAME).map,--print-memory-usage,--no-warn-rwx-segments -T $(SRC_DIR)/link_app.ld -static $(VARS)

# No libc, headers from src/libc/include
ifeq ($(CONFIG_NO_LIBC),y)
LIBC_INC = -nostdinc -isystem $(SRC_DIR)/libc/include
LIBC_LFLAGS = -nostdlib
CFLAGS += -ffreestanding $(LIBC_INC)
AFLAGS += $(LIBC_INC)
else
LIBC_LFLAGS = -nostartfiles
endif
LFLAGS += $(LIBC_LFLAGS)

# Third-party code: no warnings
$(BUILD_DIR)/$(SRC_DIR)/external/%: CFLAGS += -w

#CFLAGS +=  -O0 -ggdb
#AFLAGS +=  -ggdb

# Sources
OBJS = $(SRC:%=$(BUILD_DIR)/%.o)
DEPS = $(OBJS:.o=.d)

# Includes
INC_FLAGS = $(addprefix -I,$(INC)) $(addprefix -isystem ,$(SYS_INC))
INC_FLAGS += -MMD -MP

# Targets

# Regenerated every run, written only when the config changed:
# a new config (config.mk or command line) rebuilds all objects
$(AUTOCONF_H): FORCE
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)printf '%s\n' '/* Generated from $(CONFIG_MK), do not edit */' \
		$(foreach v,$(AUTOCONF_DEFS),'#define $(v) 1') > $@.tmp
	$(CMD_PREFIX)if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; echo GEN $@; fi

FORCE:
.PHONY: FORCE

$(BUILD_DIR)/%.c.o: %.c $(AUTOCONF_H)
	@echo CC $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(CC) $(INC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.s.o: %.s $(AUTOCONF_H)
	@echo AS $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(AS) $(INC_FLAGS) $(AFLAGS) -c $< -o $@

$(BUILD_DIR)/%.S.o: %.S $(AUTOCONF_H)
	@echo AS $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(AS) $(INC_FLAGS) $(AFLAGS) -c $< -o $@

HOSTCC        ?= gcc
MKAPPSUM       = $(BUILD_DIR)/mkappsum

# Host tool: image checksum in the header, checked by the bootloader
$(MKAPPSUM): $(SRC_DIR)/bootloader/mkappsum.c
	@echo HOSTCC $@
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(HOSTCC) -O2 -o $@ $<

$(BUILD_DIR)/$(TARGET_NAME).bin: $(OBJS) $(SRC_DIR)/link_app.ld $(MKAPPSUM)
	@echo CONFIG: $(AUTOCONF_DEFS)
	@echo LD $(BUILD_DIR)/$(TARGET_NAME).elf
	$(CMD_PREFIX)${LD} -o $(BUILD_DIR)/$(TARGET_NAME).elf ${LFLAGS} $(OBJS)
	$(CMD_PREFIX)${OBJCOPY} -O binary -S $(BUILD_DIR)/$(TARGET_NAME).elf $(BUILD_DIR)/$(TARGET_NAME).bin
	$(CMD_PREFIX)$(MKAPPSUM) $(BUILD_DIR)/$(TARGET_NAME).bin

all: $(BUILD_DIR)/$(TARGET_NAME).bin

# Bootloader
BOOT_NAME      = allwinner_d1_bootloader
BOOT_EGON      = $(BUILD_DIR)/$(BOOT_NAME)_egon.bin
MKSUNXIBOOT    = $(BUILD_DIR)/mksunxiboot

include $(SRC_DIR)/bootloader/Makefile

BOOT_OBJS   = $(BOOT_SRC:%=$(BUILD_DIR)/%.boot.o)
BOOT_DEPS   = $(BOOT_OBJS:.o=.d)
BOOT_OPT   ?= -Os
BOOT_CFLAGS = $(CFLAGS) $(BOOT_OPT) -fno-tree-loop-distribute-patterns -DBOOTLOADER
BOOT_AFLAGS = $(AFLAGS) -DBOOTLOADER
BOOT_LFLAGS = $(DEVICE) -Wl,--gc-sections,-Map=$(BUILD_DIR)/$(BOOT_NAME).map,--print-memory-usage,--no-warn-rwx-segments \
              -T $(SRC_DIR)/link_boot.ld -static $(LIBC_LFLAGS)

$(BUILD_DIR)/%.c.boot.o: %.c $(AUTOCONF_H)
	@echo CC $<
	$(CMD_PREFIX)mkdir -p $(dir $@)
	$(CMD_PREFIX)$(CC) $(INC_FLAGS) $(BOOT_CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.s.boot.o: %.s $(AUTOCONF_H)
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

# SD card layout (512-byte sectors):
#   0                MBR: one FAT32 partition, from 64 MB, 64 MB long
#   256    (128 KB)  bootloader (eGON)
#   32800            application
#   131072 (64 MB)   FAT32 partition
# make sd           image/<board>_sd_image.img: bootloader + application only
#                   (< 64 MB, no MBR)
# make sd-fat       image/<board>_sd_image_fat.img: MBR + bootloader +
#                   application + a FAT32 file system with /hello.txt and /VideoShip.obj
#                   (needs mkfs.fat: dosfstools, sfdisk, mcopy: mtools)
# make sd-burn      _sd_image.img, sectors 1 .. 64 MB: bootloader + application;
#                   the card's MBR (sector 0) and FAT32 partition are not touched
# make sd-fat-burn  _sd_image_fat.img, whole: MBR, bootloader, application and
#                   the FAT32 partition (card files are lost)
SD_FAT_IMAGE     = $(SD_IMAGE:.img=_fat.img)
SD_FAT_TMP       = $(BUILD_DIR)/sd_fat.img

$(SD_IMAGE): all boot
	@echo SD $(SD_IMAGE)
	$(CMD_PREFIX)mkdir -p $(dir $(SD_IMAGE))
	$(CMD_PREFIX)rm -f $(SD_IMAGE)
	$(CMD_PREFIX)dd if=$(BOOT_EGON) of=$(SD_IMAGE) bs=8192 seek=16 conv=notrunc
	$(CMD_PREFIX)dd if=$(BUILD_DIR)/$(TARGET_NAME).bin of=$(SD_IMAGE) bs=512 seek=32800 conv=notrunc

sd: $(SD_IMAGE)

# FAT32 file system into the image first, then the MBR (sfdisk checks
# that the partition fits in the image).
# mkfs.fat: 65536 KB = 64 MB, 1 sector (512 B) per cluster (FAT32 needs
# 65525+ clusters: 64 MB gives ~129000), 131072 hidden sectors = the
# partition start. sfdisk: start 131072 (64 MB), 131072 sectors (64 MB),
# type c = FAT32 LBA. Small partition: sd-fat-burn writes only 128 MB.
# Test file for "ls": /hello.txt, model for "render": /VideoShip.obj (mcopy: mtools)
# Own file image/<board>_sd_image_fat.img: starts as a copy of the sd image
sd-fat: $(SD_IMAGE)
	@echo SD FAT32 64 MB at 64 MB: $(SD_FAT_IMAGE)
	$(CMD_PREFIX)cp $(SD_IMAGE) $(SD_FAT_IMAGE)
	$(CMD_PREFIX)rm -f $(SD_FAT_TMP)
	$(CMD_PREFIX)mkfs.fat -F 32 -s 1 -h 131072 -n AWH_SD -C $(SD_FAT_TMP) 65536 > /dev/null
	$(CMD_PREFIX)echo "Hello from the Allwinner D1 HAL SD card" > $(BUILD_DIR)/hello.txt
	$(CMD_PREFIX)mcopy -i $(SD_FAT_TMP) $(BUILD_DIR)/hello.txt ::/hello.txt
	$(CMD_PREFIX)mcopy -i $(SD_FAT_TMP) $(SRC_DIR)/external/render/models/VideoShip.obj ::/VideoShip.obj
	$(CMD_PREFIX)dd if=$(SD_FAT_TMP) of=$(SD_FAT_IMAGE) bs=1M seek=64 conv=notrunc
	$(CMD_PREFIX)printf 'label: dos\nstart=131072, size=131072, type=c\n' | sfdisk -q $(SD_FAT_IMAGE)

# SD images for all boards: image/<board>_sd_image.img
PLATFORMS = DEVTERM:MIPI UCONSOLE:MIPI SIPEED:RGB
NO_BOARD  = CONFIG_PLATFORM_DEVTERM= CONFIG_PLATFORM_UCONSOLE= CONFIG_PLATFORM_SIPEED= \
            CONFIG_LCD_LVDS= CONFIG_LCD_MIPI= CONFIG_LCD_RGB=

platforms:
	$(CMD_PREFIX)set -e; for p in $(PLATFORMS); do \
		board=$${p%%:*}; lcd=$${p##*:}; \
		echo PLATFORM $$board $$lcd; \
		$(MAKE) --no-print-directory sd $(NO_BOARD) CONFIG_PLATFORM_$$board=y CONFIG_LCD_$$lcd=y; \
	done
	$(CMD_PREFIX)$(MAKE) --no-print-directory clean

# sector 1 .. 1 MB in 512-byte blocks (sector 0 skipped), then 1 MB .. 64 MB
sd-burn:
	@echo SD BURN $(SD_IMAGE): sector 1 .. 64 MB to $(SD_MOUNT), MBR kept
	$(CMD_PREFIX)sudo dd if=$(SD_IMAGE) of=$(SD_MOUNT) bs=512 skip=1 seek=1 count=2047 conv=fsync
	$(CMD_PREFIX)sudo dd if=$(SD_IMAGE) of=$(SD_MOUNT) bs=1M skip=1 seek=1 count=63 conv=fsync status=progress

sd-fat-burn:
	@echo SD FAT BURN $(SD_FAT_IMAGE): whole image to $(SD_MOUNT)
	$(CMD_PREFIX)sudo dd if=$(SD_FAT_IMAGE) of=$(SD_MOUNT) bs=1M conv=fsync status=progress

sd-clean:
	@echo REMOVE $(SD_IMAGE) $(SD_FAT_IMAGE)
	$(CMD_PREFIX)rm -rf $(SD_IMAGE) $(SD_FAT_IMAGE)

-include $(DEPS)
-include $(BOOT_DEPS)

.PHONY: all clean boot sd sd-fat sd-burn sd-fat-burn