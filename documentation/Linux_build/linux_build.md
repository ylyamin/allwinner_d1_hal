# Linux build
according article https://andreas.welcomes-you.com/boot-sw-debian-risc-v-lichee-rv-2
and https://github.com/tmolteno/d1_build


## packages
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
$HOME/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu-

## opensbi
git clone https://github.com/smaeul/opensbi
cd opensbi
git checkout d1-wip
make CROSS_COMPILE=$HOME/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- PLATFORM=generic FW_PIC=y FW_OPTIONS=0x2

## U-BOOT:
git clone https://github.com/smaeul/u-boot
cd u-boot/
git checkout d1-wip (2e89b706f5c956a70c989cd31665f1429e9a0b48)
make CROSS_COMPILE=/$HOME/toolchain/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- lichee_rv_dock_defconfig
make -j `nproc` ARCH=riscv CROSS_COMPILE=$HOME/toolchain/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- all V=1 OPENSBI=../opensbi/build/platform/generic/firmware/fw_dynamic.bin

## boot.scr
u-boot/tools/mkimage -T script -O linux -d licheerv_u-boot-bootscr.txt boot.scr

## linux kernel
#wget https://andreas.welcomes-you.com/media/files/licheerv_linux_defconfig
wget https://andreas.welcomes-you.com/media/files/licheerv-debian-rootfs_2022-03-11.tar.xz

mkdir -p linux-build/arch/riscv/configs
#cp licheerv_linux_defconfig linux-build/arch/riscv/configs/licheerv_defconfig

git clone -b d1/all https://github.com/smaeul/linux sunxi-linux
cd sunxi-linux
git checkout d1/all (b466df90d48fb7ef03f331e0c73c8012ac03a12e)
cd ..

make ARCH=riscv -C sunxi-linux/ O=$HOME/linux-build nezha_defconfig
make -j `nproc` -C linux-build ARCH=riscv CROSS_COMPILE=$HOME/riscv64-glibc-gcc-thead_20200702/bin/riscv64-unknown-linux-gnu- Image.gz dtbs

./linux_image_create.sh
./linux_image_update_kernel.sh

The login for Linux via ssh is rv/licheerv and via serial interface root/rootpwd.

add  arch/riscv/configs/nezha_defconfig

```
--- a/arch/riscv/boot/dts/allwinner/sun20i-d1-clockworkpi-v3.14.dts
+++ b/arch/riscv/boot/dts/allwinner/sun20i-d1-clockworkpi-v3.14.dts
@@ -278,7 +278,7 @@ &mmc0 {
        broken-cd;
        bus-width = <4>;
        disable-wp;
-       vmmc-supply = <&reg_dcdc1>;
+       vmmc-supply = <&reg_vcc_3v3>;
        vqmmc-supply = <&reg_vcc_3v3>;
        pinctrl-0 = <&mmc0_pins>;
        pinctrl-names = "default";
```

```
--- a/arch/riscv/boot/dts/allwinner/sun20i-d1-devterm-v3.14.dts
+++ b/arch/riscv/boot/dts/allwinner/sun20i-d1-devterm-v3.14.dts
@@ -34,6 +34,12 @@ adc@54 {
                        vref-supply = <&reg_dldo2>;
                };
        };
+
+       memory {
+                       device_type = "memory";
+                       reg = <0x40000000 0x40000000>; /* 1 GiB RAM */
+       };
+
 };
 
 &dsi {
```



Fallowing @sunxi-linux/CLAUDE.md Stady MIPI DSI LCD driver in Linux kernel repo `sunxi-linux` and convert to bare-metal implementation in `src`.

I need refactor  @allwinner_d1_hal/src/awh_lib/mipi_dsi.c to change #define PANEL_* to info from src/drivers/icn9707_480x1280.c timing structure