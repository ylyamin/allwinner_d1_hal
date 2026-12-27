# main(): main_superloop.c (one loop), or with CONFIG_USE_SCHEDULER=y
# main_scheduler.c (tasks, scheduler/)
ifeq ($(CONFIG_USE_SCHEDULER),y)
SRC +=	$(SRC_DIR)/application/main_scheduler.c
SRC +=	$(SRC_DIR)/application/scheduler/scheduler.c
else
SRC +=	$(SRC_DIR)/application/main_superloop.c
endif
SRC-$(CONFIG_USE_USB) +=	$(SRC_DIR)/application/hid_app.c
SRC +=	$(SRC_DIR)/application/console_task.c
SRC +=	$(SRC_DIR)/application/command.c
SRC-$(CONFIG_USE_DOOM) +=	$(SRC_DIR)/application/doom/doom_task.c
SRC-$(CONFIG_USE_DOOM) +=	$(SRC_DIR)/application/doom/doom_music.c
SRC-$(CONFIG_USE_DOOM) +=	$(SRC_DIR)/application/doom/doom1_wad.S
# .incbin is invisible to -MMD: rebuild when the wad changes
$(BUILD_DIR)/$(SRC_DIR)/application/doom/doom1_wad.S.o: $(SRC_DIR)/external/puredoom/doom1.wad
SRC-$(CONFIG_USE_DOOM) +=	$(SRC_DIR)/application/doom/m_fixed.c
SRC-$(CONFIG_USE_DOOM) +=	$(SRC_DIR)/application/doom/i_video.c
SRC-$(CONFIG_USE_RENDER) +=	$(SRC_DIR)/application/render/render_task.c
SRC-$(CONFIG_USE_RENDER) +=	$(SRC_DIR)/application/render/render_model.S
# .incbin is invisible to -MMD: rebuild when the model changes
$(BUILD_DIR)/$(SRC_DIR)/application/render/render_model.S.o: $(SRC_DIR)/external/render/models/f22.obj
# xv6 (submodule xv6-riscv): built by its own Makefile for PLATFORM=d1 with
# this toolchain (kernel + fs.img on a RAM disk), the image embedded here and
# started by the "xv6" command.
# xv6 builds in its source tree, so it is built in a copy in BUILD_DIR (the
# submodule stays clean, Windows and Linux builds do not mix). cp -u: only
# changed files, timestamps kept: its make rebuilds only what changed.
# MAKEFLAGS emptied: our command line variables are not for it.
XV6_DIR   = $(SRC_DIR)/external/xv6-riscv
XV6_BUILD = $(BUILD_DIR)/xv6
SRC-$(CONFIG_USE_XV6) +=	$(SRC_DIR)/application/xv6/xv6_task.c
SRC-$(CONFIG_USE_XV6) +=	$(SRC_DIR)/application/xv6/xv6_image.S
$(BUILD_DIR)/$(SRC_DIR)/application/xv6/xv6_image.S.o: $(XV6_BUILD)/kernel/kernel.bin
$(BUILD_DIR)/$(SRC_DIR)/application/xv6/xv6_image.S.o: AFLAGS += -DXV6_IMAGE=\"$(XV6_BUILD)/kernel/kernel.bin\"
$(XV6_BUILD)/kernel/kernel.bin: FORCE
	@echo XV6 $@
	$(CMD_PREFIX)mkdir -p $(XV6_BUILD)
	$(CMD_PREFIX)cp -rup $(XV6_DIR)/kernel $(XV6_DIR)/user $(XV6_DIR)/mkfs $(XV6_DIR)/Makefile $(XV6_DIR)/README $(XV6_BUILD)/
	$(CMD_PREFIX)MAKEFLAGS= $(MAKE) -s -C $(XV6_BUILD) PLATFORM=d1 TOOLPREFIX=$(CROSS_COMPILE) kernel/kernel.bin
SRC-$(CONFIG_USE_NES) +=	$(SRC_DIR)/application/nes/nes_task.c
SRC-$(CONFIG_USE_WALLPAPER) +=	$(SRC_DIR)/application/wallpaper/wallpaper.c
SRC-$(CONFIG_USE_WALLPAPER) +=	$(SRC_DIR)/application/wallpaper/wallpaper.S
# .incbin is invisible to -MMD: rebuild when the picture changes
$(BUILD_DIR)/$(SRC_DIR)/application/wallpaper/wallpaper.S.o: $(SRC_DIR)/application/wallpaper/wallpaper.bgra

INC +=	$(SRC_DIR)/application/scheduler/
INC +=	$(SRC_DIR)/application/doom/
INC +=	$(SRC_DIR)/application/wallpaper/
INC +=	$(SRC_DIR)/application/render/
INC +=	$(SRC_DIR)/application/xv6/
INC +=	$(SRC_DIR)/application/nes/
INC +=	$(SRC_DIR)/application

