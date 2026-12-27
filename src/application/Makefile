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
$(BUILD_DIR)/$(SRC_DIR)/application/render/render_model.S.o: $(SRC_DIR)/external/render/models/VideoShip.obj
SRC-$(CONFIG_USE_WALLPAPER) +=	$(SRC_DIR)/application/wallpaper/wallpaper.c
SRC-$(CONFIG_USE_WALLPAPER) +=	$(SRC_DIR)/application/wallpaper/wallpaper.S
# .incbin is invisible to -MMD: rebuild when the picture changes
$(BUILD_DIR)/$(SRC_DIR)/application/wallpaper/wallpaper.S.o: $(SRC_DIR)/application/wallpaper/wallpaper.bgra

INC +=	$(SRC_DIR)/application/scheduler/
INC +=	$(SRC_DIR)/application/doom/
INC +=	$(SRC_DIR)/application/wallpaper/
INC +=	$(SRC_DIR)/application/render/
INC +=	$(SRC_DIR)/application

