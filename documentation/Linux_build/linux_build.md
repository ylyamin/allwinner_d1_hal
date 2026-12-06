# Linux build for ClockworkPi DevTerm and Allwinner D1H
Based on [tmolteno/d1_build](https://github.com/tmolteno/d1_build).

All steps run in the home folder, the scripts at the end expect it:
```sh
cd $HOME
cp <allwinner_d1_hal>/documentation/Linux_build/* .   # scripts and boot script
```

## Packages to install on the host
```sh
sudo apt install git make build-essential flex bison libncurses-dev libfontconfig1
sudo apt install python3-setuptools python3-dev swig openssl libssl-dev
```

## Toolchain
```sh
wget https://github.com/YuzukiHD/sunxi-bsp-toolchains/releases/download/1.0.0/riscv64-glibc-gcc-thead_20200702.tar.xz
tar -xf riscv64-glibc-gcc-thead_20200702.tar.xz
export CROSS_COMPILE=$HOME/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu-
```

## OpenSBI
```sh
git clone -b d1-wip https://github.com/smaeul/opensbi
make -C opensbi PLATFORM=generic FW_PIC=y FW_OPTIONS=0x2
```

## U-Boot
```sh
git clone -b d1-wip https://github.com/smaeul/u-boot
git -C u-boot checkout 2e89b706f5c956a70c989cd31665f1429e9a0b48
make -C u-boot ARCH=riscv lichee_rv_dock_defconfig
make -C u-boot -j`nproc` ARCH=riscv OPENSBI=../opensbi/build/platform/generic/firmware/fw_dynamic.bin all
```

## boot.scr
```sh
u-boot/tools/mkimage -T script -O linux -d licheerv_u-boot-bootscr.txt boot.scr
```

## Linux kernel
```sh
git clone -b d1/all https://github.com/smaeul/linux sunxi-linux
git -C sunxi-linux checkout b466df90d48fb7ef03f331e0c73c8012ac03a12e
mkdir -p linux-build/arch/riscv/configs
wget -P linux-build/arch/riscv/configs https://raw.githubusercontent.com/smaeul/linux/riscv/d1-wip/arch/riscv/configs/nezha_defconfig
make -C sunxi-linux O=$HOME/linux-build ARCH=riscv nezha_defconfig
make -C linux-build -j`nproc` ARCH=riscv Image.gz dtbs
```

## Root fs
```sh
wget https://andreas.welcomes-you.com/media/files/licheerv-debian-rootfs_2022-03-11.tar.xz
```

## Build the SD card image
```sh
./linux_image_create.sh         # image.img: bootloader, kernel, device tree, root fs
./linux_image_update_kernel.sh  # later: update only kernel and boot files
```
Both scripts copy `image.img` to `/mnt/hgfs/share` (VM shared folder), change it for your setup.

Login: ssh `rv` / `licheerv`, serial console `root` / `rootpwd`.

## Asking AI to work with the Linux repo
Scope file `sunxi-linux/CLAUDE.md` (bare-metal file names as they were at that time):
```
# Kernel-to-Baremetal Scope (ClockworkPi DevTerm R-01 / Allwinner D1-H)

Target: Study MIPI DSI LCD driver in Linux kernel repo `sunxi-linux` and convert to bare-metal implementation in `src`. Extract initialization sequences, clock/timing registers values, TCON registers, DSI-PHY registers, MIPI-DSI initialization sequence commands and convert to bare-metal RISC-V project.

## Allowed Kernel Paths
Only read, grep, or search inside these paths (plus `include/dt-bindings/` when resolving DTS constants):
- `arch/riscv/configs/nezha_defconfig`
- `arch/riscv/boot/dts/allwinner/` (target file `arch/riscv/boot/dts/allwinner/sun20i-d1-devterm-v3.14.dts`)
- `drivers/gpu/drm/panel/panel-clockwork-cwd686.c`
- `drivers/gpu/drm/sun4i/`
- `drivers/gpu/drm/bridge/`
- `drivers/video/backlight/`
- `drivers/clk/sunxi-ng/`
- `drivers/pinctrl/sunxi/`
- `drivers/phy/allwinner/phy-sun6i-mipi-dphy.c`
- `include/drm/`
- `include/video/`
- `include/dt-bindings/`

## Forbidden Paths
Never search or open:
- `arch/x86/`, `arch/arm/`, `arch/arm64/`, `arch/mips/`, `arch/powerpc/`
- `drivers/net/`, `drivers/sound/`, `sound/`, `drivers/media/`, `drivers/usb/`, `drivers/spi/`, `drivers/i2c/` (unless tracing a specific panel/backlight bus referenced in DTS)
- `drivers/staging/`, `fs/`, `net/`, `tools/`, `Documentation/`

## Allowed Baremetal Paths
- `allwinner_d1_hal/src/awh_f133`
- `allwinner_d1_hal/src/awh_lib`
- `allwinner_d1_hal/src/components`
- `allwinner_d1_hal/src/drivers`

## Required Output Format for Baremetal Porting
What exactly needs to change in the files to have a working project
- `allwinner_d1_hal/src/drivers/icn9707_480x1280.c`
- `allwinner_d1_hal/src/components/dispaly_task.c`
- `allwinner_d1_hal/src/awh_lib/tcon_lcd_dsi.c`
- `allwinner_d1_hal/src/awh_lib/mipi_dsi.c`
```
## Prompt
```
Following @sunxi-linux/CLAUDE.md, study the MIPI DSI LCD driver in the Linux kernel repo `sunxi-linux` and convert it to a bare-metal implementation in `allwinner_d1_hal`.
```