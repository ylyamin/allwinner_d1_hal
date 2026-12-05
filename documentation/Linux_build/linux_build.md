# Linux build
according https://github.com/tmolteno/d1_build


## Packages
sudo apt install git
sudo apt install make
sudo apt install build-essential
sudo apt install libfontconfig1
sudo apt install ncurses-devel
sudo apt install libncurses-dev
sudo apt install build-essential
sudo apt install flex bison
sudo apt install python3-setuptools
sudo apt install swig
sudo apt install python3-dev
sudo apt install openssl
sudo apt install libssl-dev

## toolchain
wget https://github.com/YuzukiHD/sunxi-bsp-toolchains/releases/download/1.0.0/riscv64-glibc-gcc-thead_20200702.tar.xz
tar -xf riscv64-glibc-gcc-thead_20200702.tar.xz

## opensbi
git clone -b d1-wip https://github.com/smaeul/opensbi
make CROSS_COMPILE=$HOME/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- PLATFORM=generic FW_PIC=y FW_OPTIONS=0x2

## U-BOOT:
git clone d1-wip https://github.com/smaeul/u-boot (2e89b706f5c956a70c989cd31665f1429e9a0b48)
make CROSS_COMPILE=/$HOME/toolchain/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- lichee_rv_dock_defconfig
make -j `nproc` ARCH=riscv CROSS_COMPILE=$HOME/toolchain/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- all V=1 OPENSBI=../opensbi/build/platform/generic/firmware/fw_dynamic.bin

## boot.scr
u-boot/tools/mkimage -T script -O linux -d licheerv_u-boot-bootscr.txt boot.scr

## linux kernel
git clone -b d1/all https://github.com/smaeul/linux sunxi-linux (b466df90d48fb7ef03f331e0c73c8012ac03a12e)
mkdir -p linux-build/arch/riscv/configs
cp nezha_defconfig linux-build/arch/riscv/configs/nezha_defconfig
make ARCH=riscv -C sunxi-linux/ O=$HOME/linux-build nezha_defconfig
make -j `nproc` -C linux-build ARCH=riscv CROSS_COMPILE=$HOME/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- Image.gz dtbs

## root fs
wget https://andreas.welcomes-you.com/media/files/licheerv-debian-rootfs_2022-03-11.tar.xz

./linux_image_create.sh
./linux_image_update_kernel.sh

The login for Linux via ssh is rv/licheerv and via serial interface root/rootpwd.


CLAUDE.md 
# Kernel-to-Baremetal Scope (ClockworkPi DevTerm R-01 / Allwinner D1-H)

Target: Stady MIPI DSI LCD driver in Linux kernel repo `sunxi-linux` and convert to bare-metal implementation in `src`. Extract initialization sequences, clock/timing registers values, TCON registers, DSI-PHY registers, MIPI-DSI initialization sequence commands and convert to bare-metal RISC-V project.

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
What exactly need to change in files to have working project
- `allwinner_d1_hal/src/drivers/icn9707_480x1280.c`
- `allwinner_d1_hal/src/components/dispaly_task.c`
- `allwinner_d1_hal/src/awh_lib/tcon_lcd_dsi.c`
- `allwinner_d1_hal/src/awh_lib/mipi_dsi.c`

Comand: 
Fallowing @sunxi-linux/CLAUDE.md Stady MIPI DSI LCD driver in Linux kernel repo `sunxi-linux` and convert to bare-metal implementation in `src`.

I need refactor  @allwinner_d1_hal/src/awh_lib/mipi_dsi.c to change #define PANEL_* to info from src/drivers/icn9707_480x1280.c timing structure