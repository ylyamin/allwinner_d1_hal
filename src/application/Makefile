SRC +=	$(SRC_DIR)/application/main.c
SRC +=	$(SRC_DIR)/application/hid_app.c
SRC +=	$(SRC_DIR)/application/console_task.c
SRC +=	$(SRC_DIR)/application/command.c
SRC +=	$(SRC_DIR)/application/doom/doom_task.c
SRC +=	$(SRC_DIR)/application/doom/doom1_wad.S
# .incbin is invisible to -MMD: rebuild when the wad changes
$(BUILD_DIR)/$(SRC_DIR)/application/doom/doom1_wad.S.o: $(SRC_DIR)/external/puredoom/doom1.wad
SRC +=	$(SRC_DIR)/application/doom/m_fixed.c
SRC +=	$(SRC_DIR)/application/doom/i_video.c

INC +=	$(SRC_DIR)/application/doom/
INC +=	$(SRC_DIR)/application

