# Overview
HAL (Hardware Abstraction Layer) for [Allwinner D1H](https://d1.docs.aw-ol.com/en/) RISC-V MCU.<br>
Is minimal bare-metal C library to control periphery could be used to run own OS or whatever.Library register-level , dependency-free, no libc.<br>
Mostly based on [allwinner_t113](https://github.com/robots/allwinner_t113), [p-boot](https://github.com/davidwed/p-boot) and [hftrx_tinyusb](https://github.com/ua1arn/hftrx_tinyusb) projects.

### You can play DOOM on this!
<p align="center"><img src="documentation/Pics/Devterm_R01_doom.jpg" alt="Devterm_R01_doom" width="50%"></p>

- Working LCD graphics with MIPI DSI/LVDS/RGB
- Keyboard, Mouse by USB 2.0/1.0 
- Audio codec
- Lightweait bootloader
- SD card interface
- UART, GPIO, I2C
- DCache, DMA

### Executed at hardware such as:
- [ClockworkPi DevTerm R-01](https://www.clockworkpi.com/home-devterm)
- [ClockworkPi uConsole R-01](https://www.clockworkpi.com/uconsole)
- [Sipeed Lichee RV + Dock](https://wiki.sipeed.com/hardware/en/lichee/RV/Dock.html)

## Pre-built SD card images:
- ClockworkPi DevTerm R01: [devterm_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/devterm_sd_image.img)
- ClockworkPi uConsole R01: [uconsole_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/uconsole_sd_image.img)
- Sipeed Lichee RV: [sipeed_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/sipeed_sd_image.img)

Windows - Could use [balena](https://etcher.balena.io/#download-etcher) for flash image to SD card.<br>
Linux - ```dd if=image/<platform>_sd_image.img of=/dev/sdb```

## Environment
1. Compilation tested on Ubuntu 22.04.3 64x.
On machine need to be installed make environment:
```sh
sudo apt install git make build-essential pkg-config libusb-1.0-0-dev libncurses5-dev unzip screen
```
2. Can use Windows 10 64x as a host and Ubuntu VM as a guest for compilation.
Repo was downloaded to a shared folder in Windows and then mounted in Ubuntu:
```sh
sudo apt install open-vm-tools
sudo mkdir /mnt/hgfs/
sudo vmhgfs-fuse .host:/share /mnt/hgfs/ -o allow_other -o uid=1000
cat /etc/fstab
.host:/ /mnt/hgfs/  fuse.vmhgfs-fuse  defaults,allow_other,uid=1000 0 0
```

## Build toolchain
To specify toolchain installation folder modify ```TOOLCHAIN_INSTALL_DIR``` in ```environment.sh``` then execute ```source ./environment.sh``` or add to ```~/.bashrc```

Installing toolchain:
```sh
make toolchain
#T-HEAD_DebugServer will request specify installation dir, should be the same as TOOLCHAIN_INSTALL_DIR
```
Will be installed:
- xpack-riscv-none-elf-gcc-14.2.0-2-linux-x64 (compilator)
- xfel                  (for flash MCU by USB)
- T-HEAD_DebugServer    (for DEBUG by JTAG)

## Build project
Board configuration is selected in [src/config.mk](src/config.mk), one option per group:
```make
CONFIG_SOC_D1H=y            # _D1H | _D1S
CONFIG_PLATFORM_DEVTERM=y   # _DEVTERM | _UCONSOLE | _SIPEED
CONFIG_LCD_MIPI=y           # _LVDS | _MIPI | _RGB
```
Options can also be overridden from the command line, e.g. `make CONFIG_LCD_MIPI= CONFIG_LCD_RGB=y`.
```sh
make submodules # Clone external sources
make clean #Clean all objects
make #Build binnary
make boot #Build bootloader
make flash #Flash firmware to MCU by USB-XFEL
make sd #Build SD card image
make sd-burn #FFlash to SD card
sudo screen /dev/ttyUSB0 115200 #connect UART with config 115200, 8N1
```

## Debugging
For debugging used Sipeed RV-Debugger Plus with [T-Head CKLink firmware](https://github.com/bouffalolab/bouffalo_sdk/tree/master/tools/cklink_firmware). To connect debugger to board need use MicroSD breakout board because in D1H JTAG pins mapped to SD Card [pins](https://linux-sunxi.org/JTAG). For flash firmware to Sipeed RV-Debugger Plus - Press and hold the boot pin in debugger then plug the usb in the computer to go to the boot mode, then flash:
```sh
make debug-burn
```
To start GDB session:
```sh
make debug
```

## Hardware details
Additional hardware was used:
- FTDI 2248-c USB/UART adapter
- Sipeed RV-Debugger Plus
- MicroSD_Sniffer
- USB hub
- [How to connect UART](documentation/Pics/Devterm_R01_uart.jpg)
- [How to connect Debugger](documentation/Pics/Devterm_R01_assembly.jpg)

## Contributing
Code style and driver template: [CONTRIBUTING.md](CONTRIBUTING.md)

## License
[GPL-3.0-or-later](LICENSE). Third-party code keeps its own license

## TODO
- what toolchain better
- UART: TX by IRQ instead of blocking
- SD: SMHC internal DMA instead of FIFO
- G2D: more functions, PNG ? and alpha channel
- LCD: double buffered output
- PWM: LCD backlight
- Watchdog: `reboot` command
- pipes to display buffers
- USB: EHCI/OHCI auto switch
- Library `*.a` and external applications ?
- FreeRTOS

## Links for articles
https://forum.clockworkpi.com/t/r-01-library-for-small-os/15602 <br>
https://bbs.aw-ol.com/topic/6113/r-01-library-for-small-os <br>
https://whycan.com/t_11784.html <br>


