# Allwinner D1 HAL
AWH - baremetal hardware abstraction layer for the [Allwinner D1H](https://d1.docs.aw-ol.com/en/) RISC-V SoC (XuanTie C906).<br>
Register-level C library, no libc, no dependencies: a small, readable base for your own OS, game, emulator or hardware experiment.<br>
(Based on [allwinner_t113](https://github.com/robots/allwinner_t113), [p-boot](https://github.com/davidwed/p-boot) and [hftrx_tinyusb](https://github.com/ua1arn/hftrx_tinyusb))

### You can play DOOM on this!
<p align="center"><img src="documentation/Pics/Devterm_R01_doom.jpg" alt="Devterm_R01_doom" width="50%"></p>

## Features
- LCD graphics: MIPI DSI, LVDS, RGB, with 2D rotation and scaling
- Double buffered LCD output
- Framebuffer terminal with console commands
- USB host: keyboard, mouse (EHCI USB2.0/OHCI USB 1.1)
- Audio codec with DMA, Doom sound and music
- SD card, FAT32 support
- DMA, D-cache, timers, thermal sensor
- UART, GPIO, PWM, SPI, I2C, AXP228 PMIC
- Own lightweight bootloader and scheduler
- xv6 with uart [Unix v6 MIT OS](https://github.com/mit-pdos/xv6-riscv)

## Tested hardware
- [ClockworkPi DevTerm R-01](https://www.clockworkpi.com/home-devterm)
- [ClockworkPi uConsole R-01](https://www.clockworkpi.com/uconsole) (not tested yet)
- [Sipeed Lichee RV + Dock](https://wiki.sipeed.com/hardware/en/lichee/RV/Dock.html)

## Quick start
Download the SD card image for your device:
- ClockworkPi DevTerm R-01: [devterm_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/devterm_sd_image.img)
- ClockworkPi uConsole R-01: [uconsole_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/uconsole_sd_image.img)
- Sipeed Lichee RV: [sipeed_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/sipeed_sd_image.img)

Write it to an SD card with [balenaEtcher](https://etcher.balena.io/#download-etcher) on Windows, or on Linux: `dd if=<platform>_sd_image.img of=/dev/sdX`<br>
Console on UART: 115200 8N1, `sudo screen /dev/ttyUSB0 115200`, type `help`.

## Build
### Environment
1. Ubuntu 22.04 x64:
```sh
sudo apt install git wget unzip make gcc libc6-dev pkg-config libusb-1.0-0-dev screen fdisk dosfstools mtools
```
2. Windows with Ubuntu in a virtual machine and the repository in a shared folder:
```sh
sudo apt install open-vm-tools
sudo mkdir /mnt/hgfs/
sudo vmhgfs-fuse .host:/share /mnt/hgfs/ -o allow_other -o uid=1000
# /etc/fstab
.host:/ /mnt/hgfs/  fuse.vmhgfs-fuse  defaults,allow_other,uid=1000 0 0
# in Windows:
net stop "VMware NAT Service" && net start "VMware NAT Service"
```

### Toolchain
Set the install folder `TOOLCHAIN_INSTALL_DIR` in [environment.sh](environment.sh), then `source ./environment.sh` (or add it to `~/.bashrc`) and install:
```sh
make toolchain
#T-HEAD DebugServer will asks for an install folder, use `TOOLCHAIN_INSTALL_DIR`
```
This installs:
- xpack-riscv-none-elf-gcc 14.2.0-2: compiler
- xfel: flash over USB (FEL mode)
- T-HEAD DebugServer: JTAG debugging

### Configure and build
Select the board in [src/config.mk](src/config.mk), one option per group:
```make
CONFIG_SOC_D1H=y            # D1H | D1S
CONFIG_PLATFORM_DEVTERM=y   # DEVTERM | UCONSOLE | SIPEED
CONFIG_LCD_MIPI=y           # LVDS | MIPI | RGB
```
Options can be overridden on the command line, e.g. `make CONFIG_LCD_MIPI= CONFIG_LCD_RGB=y` or by copy config `make CONFIG_MK=src/config_test.mk`.
```sh
make submodules     # clone external sources
make                # build application
make boot           # build bootloader
make flash          # load application over USB (xfel)
make sd             # build SD card image in image/
make platforms      # SD card images for DevTerm, uConsole, Sipeed
make sd-burn        # write SD card image
make clean          # remove build output
```

## Debugging
GDB over JTAG used special hardware "Sipeed RV-Debugger Plus" with [T-Head CKLink firmware](https://github.com/bouffalolab/bouffalo_sdk/tree/master/tools/cklink_firmware). T-Head-DebugServer connect C906 with GDB. On D1H the JTAG pins are shared with the [SD card pins](https://linux-sunxi.org/JTAG), need to connect JTAG through a MicroSD breakout board.

Flash the CKLink firmware: hold the boot button on the debugger, plug it into USB, then:
```sh
make debug-burn
```
Start a GDB session:
```sh
make debug
```

Equipment used: FTDI 232R, USB/UART adapter, Sipeed RV-Debugger Plus, MicroSD sniffer, USB hub.
- [UART wiring](documentation/Pics/Devterm_R01_uart.jpg)
- [Debugger wiring](documentation/Pics/Devterm_R01_assembly.jpg)

## Source tree
```
src/
  board_start.s/.c  startup: clocks, UART, interrupts
  bootloader/       DRAM init, loads application from SD
  awh_f133/         register maps, memcpy/memset
  awh_lib/          SoC drivers: ccu, gpio, uart, twi, dmac, audio, smhc, de, g2d, tcon_lcd, mipi_dsi ...
  drivers/          board drivers: ClockworkPi LCD, AXP228 power management
  components/       display and USB tasks
  application/      terminal, console commands, Doom
  libc/include/     minimal libc headers
  external/         tinyusb, PureDOOM, tinyprintf, tlsf(heap)
```

## Documentation
Datasheets, manuals: [documentation/documentation.md](documentation/documentation.md)

## TODO
- FreeRTOS, Wi-Fi
- Library `*.a` and external applications

## Articles
- [ClockworkPi forum](https://forum.clockworkpi.com/t/running-doom-on-r-01-without-linux)
- [WhyCan forum](https://whycan.com/t_13243.html)
- [Allwinner forum](https://bbs.aw-ol.com/topic/6113/r-01-library-for-small-os)

Wallpaper image: public domain (CC0), see CREDITS.md