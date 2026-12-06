## Runed Doom without Linux on R-01

Hi all,

Finnaly working [bare-metal library](https://github.com/ylyamin/allwinner_d1_hal) for R-01 core Devterm/uConsole (R-01 is [Allwinner D1H RISC-V SOC](https://d1.docs.aw-ol.com/en/))<br> 
Register-level C library, no libc, no dependencies, no Linux<br> 
You can play DOOM on this! Or write your own OS, game, emulator or hardware experiment.
<p align="center"><img src="Pics/Devterm_R01_doom.jpg" alt="Devterm_R01_doom" width="50%"></p>

Tested in [ClockworkPi DevTerm R-01](https://www.clockworkpi.com/home-devterm), should work in [uConsole R-01](https://www.clockworkpi.com/uconsole) too - appreciate if someone can test.<br> 

Ready SD card images:
- ClockworkPi DevTerm R-01: [devterm_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/devterm_sd_image.img)
- ClockworkPi uConsole R-01: [uconsole_sd_image.img](https://github.com/ylyamin/allwinner_d1_hal/releases/latest/download/uconsole_sd_image.img)

Or 

```sh
make                
make flash          
```

Everything actually is based on @robots [allwinner_t113](https://github.com/robots/allwinner_t113) and @[p-boot](https://github.com/davidwed/p-boot) and [hftrx_tinyusb](https://github.com/ua1arn/hftrx_tinyusb)) projects, these guys are genius.

I started this pet project 2 years ago and write times to times but stacked with LCD screen as MIPI DSI too complex and no documents. But resently I runed AI sic! and is magicly протряс Linux kernel и дописал драйвер за меня

Now is have:
- LCD graphics: MIPI DSI, LVDS, RGB, with 2D rotation and scaling
- Framebuffer terminal with console commands
- USB host: keyboard, mouse, hubs (EHCI USB 2.0 on ClockworkPi, OHCI USB 1.1 on Lichee RV)
- Audio codec with DMA, Doom sound and music
- SD card support
- DMA, D-cache, timers, thermal sensor
- UART, GPIO, I2C, AXP228 power management
- Own lightweight bootloader

Maybe someday port FreeRTOS, FAT32, Ethernet


Some [aricles](https://github.com/ylyamin/RT-Thread-on-Allwinner-D1H/blob/master/documentation/D1_5_lcd_driver.md) about [RT-Thread OS](https://github.com/ylyamin/RT-Thread-on-Allwinner-D1H) in DevTerm R-01