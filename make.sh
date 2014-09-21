#!/bin/bash
export ARCH=arm

#dtb
DTB=rk3288-pinky-rev1.dtb
if [ "$1" = "rev2" ];then
	DTB=rk3288-pinky-rev2.dtb
fi

#setup toolchain
armv7a-cros-linux-gnueabi-gcc -v 2>/dev/null
if [ $? -eq 0 ];then
	export CROSS_COMPILE=armv7a-cros-linux-gnueabi-
else
	#android toolchain
	export CROSS_COMPILE=arm-eabi-
fi

#generate .config
./chromeos/scripts/prepareconfig chromiumos-rockchip
cat << EOF >>.config
# some configs in ebuild
CONFIG_VLAN_8021Q=m
CONFIG_USB_NET_CDC_MBIM=m
CONFIG_USB_WDM=m
# get rid of modules
CONFIG_MODULE_SIG=y
CONFIG_MODULE_SIG_FORCE=y
EOF

make oldnoconfig
sed -e "s/=m/=y/" -e "/CONFIG_MAC80211_HWSIM/d" -e "/CONFIG_VIDEO_VIVI/d" -i .config
make oldnoconfig

make zImage -j`grep -E "siblings|processor" /proc/cpuinfo |wc -l` && \
make $DTB && \
cp arch/arm/boot/dts/$DTB chrome/rk3288.dtb || exit

./chrome/build_gpt_kernel.sh

#make modules -j16
#make modules_install INSTALL_MOD_PATH=./modules/
