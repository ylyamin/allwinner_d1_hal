#
# File: config.mk
# Author: ylyamin
#
# Board configuration (Kconfig-like). Included by Makefile and converted
# into $(BUILD_DIR)/autoconf.h for C code:
#   CONFIG_xxx=y        -> #define CONFIG_xxx 1
#   commented / not y   -> not defined
# Keep defaults in sync with the defaults section in src/config.h
#

# SoC (select one): D1H | D1S
CONFIG_SOC_D1H=y
# CONFIG_SOC_D1S=y

# Platform (select one): DEVTERM | UCONSOLE | SIPEED
CONFIG_PLATFORM_DEVTERM=y
#CONFIG_PLATFORM_UCONSOLE=y
# CONFIG_PLATFORM_SIPEED=y

# LCD (select one): LVDS | MIPI | RGB
# CONFIG_LCD_LVDS=y
CONFIG_LCD_MIPI=y
# CONFIG_LCD_RGB=y

# Features
CONFIG_USE_DCACHE=y
# CONFIG_USE_PMP=y
# CONFIG_USE_MMU=y
CONFIG_USE_TWI=y
# SD card driver (awh_lib/smhc.c) + console command "sd"
CONFIG_USE_SMHC=y
# Doom game (puredoom + doom1.wad, ~4 MB) + console command "doom", auto-starts
CONFIG_USE_DOOM=n

# Build without libc / libgcc / toolchain headers (-nostdlib -nostdinc):
# headers from src/libc/include, own str* in awh_f133/string_sunxi.c
CONFIG_NO_LIBC=y
