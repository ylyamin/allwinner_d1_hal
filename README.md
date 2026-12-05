# Overview

HAL (Hardware Abstraction Layer) for [Allwinner D1H](https://d1.docs.aw-ol.com/en/)/D1s/F133 RISC-V SOC.<br>
Is minimal bare-metal library could be used to run own OS or whatever. A dependency-free no libc, register-level C library.<br>
Mostly based on @robots [allwinner_t113](https://github.com/robots/allwinner_t113), [p-boot](https://github.com/davidwed/p-boot) and [hftrx_tinyusb](https://github.com/ua1arn/hftrx_tinyusb) projects.

- You can play DOOM on this!
![Lichee_RV_doom](documentation/Pics/Lichee_RV_doom.jpg)
- Working graphics with LCD MIPI DSI/LVDS/RGB
- USB Host with support USB 2.0/1.0 Keyboard, Mouse
- TWI (I2C) supported AXP228 Power management chip
- UART, GPIO
- SD scard upport
- dcache, DMA
- lightwait bootloader
- audio with volume control

## Executed at hardware such as:
- [ClockworkPi DevTerm R-01](https://www.clockworkpi.com/home-devterm)
- [ClockworkPi uConsole R-01](https://www.clockworkpi.com/uconsole)
- [Sipeed Lichee RV + Dock](https://wiki.sipeed.com/hardware/en/lichee/RV/Dock.html)

# Installation
Pre-built SD card images are published in [Releases](https://github.com/ylyamin/allwinner_d1_hal/releases), need to flash it to SD card and install to device:
- ClockworkPi DevTerm R01: [devterm_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/devterm_sd_image.img)
- ClockworkPi uConsole R01: [uconsole_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/uconsole_sd_image.img)
- Sipeed Lichee RV: [sipeed_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/sipeed_sd_image.img)

Or build it yourself with `make sd` (image is written to folder `image`, selected by `CONFIG_PLATFORM_*` in `src/config.mk`).

## Windows
Could use https://etcher.balena.io/#download-etcher for flash image to SD card.

## Linux
```sh
dd if=image/<platform>_sd_image.img of=/dev/sdb
```

## Run
Configure UART adapter to 115200 baud rate, 8N1 (screen /dev/ttyUSB0 115200).<br>
Insert flashed SD card to device OR flash by XFEL and power on

## Environment
Tested on Ubuntu 22.04.3 64x.
On machine need to be installed make environment:
```sh
sudo apt install git make build-essential pkg-config libusb-1.0-0-dev libncurses5-dev unzip screen
```
If needed to specify installation folders for toolchain please modify environment.sh script to specify this variable
- TOOLCHAIN_INSTALL_DIR - path for installation dir for toolchain ex.: $HOME/toolchain

Then execute due each session:
```sh
source ./environment.sh
```
Or add to ~/.bashrc

## Environment setup with virtual machine
In my case I was use Windows 10 64x as a host with and Ubuntu virtual machine as a guest for compilation.
Repo was downloaded to a shared folder in Windows and then mounted in Ubuntu:
```sh
sudo apt install open-vm-tools
sudo mkdir /mnt/hgfs/
sudo vmhgfs-fuse .host:/share /mnt/hgfs/ -o allow_other -o uid=1000
```
/etc/fstab example
```sh
.host:/    /mnt/hgfs/    fuse.vmhgfs-fuse    defaults,allow_other,uid=1000     0    0
```

## Build toolchain

Installing toolchain
```sh
make toolchain

* T-HEAD_DebugServer will request specify installation dir: 'Set full installing path:'
  Could be seted as $HOME/toolchain or allwinner_d1_hal/toolchain folder
```
Will be installed:
- xpack-riscv-none-elf-gcc-14.2.0-2-linux-x64 (for compiling)
- xfel                  (for flash MCU by USB)
- T-HEAD_DebugServer    (for JTAG)

## Build project

Clone all needed libs
```sh
make submodules
```

Board configuration is selected in [src/config.mk](src/config.mk), one option per group (Linux-like `CONFIG_xxx=y`, exported to C as `build/autoconf.h`):
```make
CONFIG_SOC_D1H=y            # _D1H | _D1S
CONFIG_PLATFORM_DEVTERM=y   # _DEVTERM | _UCONSOLE | _SIPEED
CONFIG_LCD_MIPI=y           # _LVDS | _MIPI | _RGB
```
Options can also be overridden from the command line, e.g. `make CONFIG_LCD_MIPI= CONFIG_LCD_RGB=y`.

Compile firmware
```sh
make
```

Clean all objects
```sh
make clean
```

Flash firmware to MCU by XFEL
```sh
make flash
```

## Build SD card image

To create SD card image in [image](image) folder (for platform selected in [src/config.mk](src/config.mk)):
```sh
make sd
```

For flash to SD card:
```sh
make sd_burn
```

## Debugging

For debugging used Sipeed RV-Debugger Plus with [T-Head CKLink firmware](https://github.com/bouffalolab/bouffalo_sdk/tree/master/tools/cklink_firmware).   
To connect debugger to board need use MicroSD breakout board because in D1H JTAG pins mapped to SD Card [pins](https://linux-sunxi.org/JTAG).

For flash firmware to Sipeed RV-Debugger Plus - Press and hold the boot pin then plug the usb in the computer to go to the boot mode. And execute command:
```sh
make debug-burn
```

To start GDB session in device that have FEL button (Sipeed Lichee RV) - press and hold the FEL button then press RESET button to go to the FEL mode, then execute command OR for device without FEL button (Clockwork Devterm) just don't insert boot SD card, press POWER button and execute command:
```sh
make debug
```

Should see at the output like this:
```
+---                                                    ---+
|  T-Head Debugger Server (Build: Oct 21 2022)             |
```

## Hardware details
- FTDI 2248-c USB/UART adapter
- Sipeed RV-Debugger Plus
- MicroSD_Sniffer

### Sipeed Lichee RV assembly
![Lichee_RV_assembly](documentation/Pics/Lichee_RV_assembly.jpg)

## Code style
- C only, no libc: standard headers from `src/libc/include`
- Builds with `-Wall` and no warnings
- Register maps only in `src/awh_f133`
- File header `/* File: name.c */`, include guard `NAME_H_`
- `#include "..."` for project headers, `#include <...>` only for libc headers
- Tabs for indentation, short comments

### Driver template
Example: [dmac.c](src/awh_lib/dmac.c), [twi.c](src/awh_lib/twi.c), [timer.c](src/awh_lib/timer.c)
1. One peripheral per file `name.c` / `name.h`, API `name_verb()`. With several instances the first argument is the instance from `device.h`: `uart_init(UART0, 115200)`, `twi_read_reg(TWI0, ...)`
2. `name_init()` does everything: clock gate and reset through `ccu_xxx_enable()`, pins, registers. Callers never touch CCU or GPIO for a driver
3. Registers only through `device.h` structs: no raw addresses, no private struct copies
4. Named bits: `#define CNTR_M_STA BV(5)` in the `.c` file, no bare numbers
5. Return `0` on success, `-1` on error. Every wait loop has a timeout
6. Polling first, then interrupts with `irq_assign()`, then DMA with `dmac`
7. Console test command for each driver: `name_test()` in the driver, added to [command.c](src/application/command.c)
8. Header: `// SPDX-License-Identifier: GPL-3.0-or-later`, `File:`, `Author:`, one line what it is

## License
[GPL-3.0-or-later](LICENSE). Third-party code keeps its own license:
- `src/external/hftrx_tinyusb_fork` - MIT
- `src/external/tinyprintf`, `src/external/tlsf` - BSD
- `src/external/puredoom` - GPL-2.0
- `src/awh_lib/dram.c`, `src/awh_f133/mem*_sunxi.c` - GPL-2.0+
- `src/awh_f133/riscv_csr.h` - Unlicense

# Links
https://forum.clockworkpi.com/t/r-01-library-for-small-os/15602 <br>
https://bbs.aw-ol.com/topic/6113/r-01-library-for-small-os <br>
https://whycan.com/t_11784.html <br>

## TODO
- Cleanup: compile warnings, unused code, one driver style
- license GPL-3
- what toolchain better
- UART: TX by IRQ instead of blocking
- SD: SMHC internal DMA instead of FIFO
- Timer: timer IRQ, delete unused `timer.c` ?
- G2D: more functions, PNG ? and alpha channel
- LCD: double buffered output
- PWM: LCD backlight
- USB: EHCI/OHCI auto switch
- Watchdog: `reboot` command
- thermal efuse
- tcon one file
- pipe to display buffers
- Library `*.a` and external applications ?
- FreeRTOS



