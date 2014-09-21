#!/bin/sh
#su - -c rockusb
while ! sudo lsusb -d 2207:320a ; do sleep 1; done
sudo ./chrome/upgrade_tool db ./chrome/loader.bin
#sudo ./chrome/upgrade_tool wl 53248 uboot.img
sudo ./chrome/upgrade_tool wl 20480 ./chrome/kernel.img
sudo ./chrome/upgrade_tool rd
ls --color
