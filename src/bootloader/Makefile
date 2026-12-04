#
# Bootloader sources (built by "make boot" with -DBOOTLOADER, see main Makefile)
#
BOOT_SRC +=	$(SRC_DIR)/board_start.s
BOOT_SRC +=	$(SRC_DIR)/board_start.c
BOOT_SRC +=	$(SRC_DIR)/bootloader/main.c

BOOT_SRC +=	$(SRC_DIR)/awh_lib/ccu.c
BOOT_SRC +=	$(SRC_DIR)/awh_lib/uart.c
BOOT_SRC +=	$(SRC_DIR)/awh_lib/gpio.c
BOOT_SRC +=	$(SRC_DIR)/awh_lib/irq.c
BOOT_SRC +=	$(SRC_DIR)/awh_lib/log.c
BOOT_SRC +=	$(SRC_DIR)/awh_lib/smhc.c
BOOT_SRC +=	$(SRC_DIR)/awh_lib/dram.c

BOOT_SRC +=	$(SRC_DIR)/awh_f133/memcpy_sunxi.c
BOOT_SRC +=	$(SRC_DIR)/awh_f133/memset_sunxi.c
BOOT_SRC-$(CONFIG_NO_LIBC) +=	$(SRC_DIR)/awh_f133/string_sunxi.c

BOOT_SRC +=	$(SRC_DIR)/external/tinyprintf/tinyprintf.c

BOOT_SRC += $(BOOT_SRC-y)
