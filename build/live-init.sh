#!/bin/busybox sh
# First program of the live CD: finds the disc, stacks a writable layer in memory on it, starts the system.
/bin/busybox --install -s /bin
export PATH=/bin
mkdir -p /proc /sys /dev /cd /sfs /rw /new
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev 2>/dev/null
i=0
while [ $i -lt 40 ]; do
	for d in /dev/sr* /dev/sd* /dev/nvme*n* /dev/vd*; do
		[ -b "$d" ] || continue
		mount -o ro -t iso9660 "$d" /cd 2>/dev/null || continue
		[ -f /cd/wavy/system.sfs ] && break 2
		umount /cd
	done
	i=$((i + 1)); sleep 0.25
done
if [ ! -f /cd/wavy/system.sfs ]; then echo "Wavy OS: the system disc was not found"; exec sh; fi
mount -o loop,ro -t squashfs /cd/wavy/system.sfs /sfs || exec sh
mount -t tmpfs -o mode=755,size=75% tmpfs /rw && mkdir /rw/up /rw/work
mount -t overlay -o lowerdir=/sfs,upperdir=/rw/up,workdir=/rw/work overlay /new || exec sh
mkdir -p /new/dev; mount --move /dev /new/dev
umount /proc /sys
exec switch_root /new /sbin/init
