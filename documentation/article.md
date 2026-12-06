## Running DOOM on R-01 without Linux

Hi all,

Finally, a working [bare-metal library](https://github.com/ylyamin/allwinner_d1_hal) for the [R-01](https://www.clockworkpi.com/product-page/copy-of-clockworkpi-core-r-01) core in DevTerm/uConsole ([Allwinner D1H RISC-V SoC, XuanTie C906](https://d1.docs.aw-ol.com/en/)).<br>
Register-level C library: no libc, no dependencies, no Linux.<br>
You can play DOOM on this! Or write your own OS, game, emulator or hardware experiment.<br>
Every driver here is a few hundred lines, and you can play with the SoC registers directly.<br>

<p align="center"><img src="Pics/Devterm_R01_doom.jpg" alt="Devterm_R01_doom" width="50%"></p>

Tested on [DevTerm R-01](https://www.clockworkpi.com/home-devterm), it should work on [uConsole R-01](https://www.clockworkpi.com/uconsole) too. **I'd appreciate it if someone could test it on a uConsole.**<br>

Ready-to-use SD card images:
- DevTerm: [devterm_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/devterm_sd_image.img)
- uConsole: [uconsole_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/uconsole_sd_image.img)

Or build it yourself:

```sh
make toolchain
make submodules
make                
make flash          
```

Everything is actually based on the @robots [allwinner_t113](https://github.com/robots/allwinner_t113), [p-boot](https://github.com/davidwed/p-boot) and [hftrx_tinyusb](https://github.com/ua1arn/hftrx_tinyusb) projects. These guys are geniuses.

I started this pet project 2 years ago and worked on it from time to time, but got stuck on the LCD: the screen stayed blank, as the MIPI DSI interface is complex and the controller has almost no documentation.
I gave up and asked an AI (shame) to read the Linux kernel for me, yes I'm new to this AI world, and it magically wrote the LCD driver and help with audio.

Now it has:
- LCD graphics: MIPI DSI, LVDS, RGB, with 2D rotation and scaling
- Framebuffer terminal with console commands
- USB host: keyboard, mouse
- Audio codec with DMA, Doom sound and music
- SD card support
- DMA, D-cache, timers, thermal sensor
- UART, GPIO, I2C, AXP228 power management
- Own lightweight bootloader

Maybe someday I'll port FreeRTOS, FAT32, Wi-Fi. Any ideas are welcome!

How to build Linux for the DevTerm, plus the prompt I gave the AI: [linux_build.md](https://github.com/ylyamin/allwinner_d1_hal/blob/main/documentation/Linux_build/linux_build.md)

To understand the hardware in more detail, see my [articles](https://github.com/ylyamin/RT-Thread-on-Allwinner-D1H/blob/master/documentation/D1_5_lcd_driver.md) about running [RT-Thread OS](https://github.com/ylyamin/RT-Thread-on-Allwinner-D1H) on the DevTerm R-01.

Previous post: [R-01 library for small OS](https://forum.clockworkpi.com/t/r-01-library-for-small-os/15602)

Thanks for reading!