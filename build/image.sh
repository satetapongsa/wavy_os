#!/bin/sh
# Turns /rootfs and /bzImage into a VirtualBox appliance and a live CD in /dist. Needs no special rights.
set -eu
W=/work; D=/dist; mkdir -p $W $D
make_disk() {
	cp -a /rootfs $W/root
	# boot partition: FAT with syslinux
	truncate -s 96M $W/boot.img; mkfs.vfat -n WAVYBOOT $W/boot.img >/dev/null
	cat > $W/syslinux.cfg <<-C
		DEFAULT wavy
		PROMPT 0
		TIMEOUT 0
		LABEL wavy
		  LINUX /wavy
		  APPEND root=PARTUUID=57415659-02 rootfstype=ext4 rw quiet loglevel=3 consoleblank=0 vt.global_cursor_default=0 net.ifnames=0 maxcpus=1 panic=20
		LABEL text
		  LINUX /wavy
		  APPEND root=PARTUUID=57415659-02 rootfstype=ext4 rw consoleblank=0 maxcpus=1 panic=20 wavy.text
	C
	mcopy -i $W/boot.img /bzImage ::/wavy; mcopy -i $W/boot.img $W/syslinux.cfg ::/syslinux.cfg
	syslinux --install $W/boot.img
	# system partition; the first start grows it to the size of the disk
	truncate -s 3G $W/root.img
	mke2fs -q -t ext4 -L WAVYROOT -m 1 -O ^metadata_csum_seed -E lazy_itable_init=1,lazy_journal_init=1,resize=67108864 -d $W/root $W/root.img
	truncate -s 30G $W/disk.img
	printf 'label: dos\nlabel-id: 0x57415659\nstart=2048, size=196608, type=c, bootable\nstart=198656, size=6291456, type=83\n' | sfdisk -q $W/disk.img
	dd if=/usr/share/syslinux/mbr.bin of=$W/disk.img bs=440 count=1 conv=notrunc 2>/dev/null
	dd if=$W/boot.img of=$W/disk.img bs=1M seek=1 conv=notrunc,sparse 2>/dev/null
	dd if=$W/root.img of=$W/disk.img bs=1M seek=97 conv=notrunc,sparse 2>/dev/null
	rm $W/boot.img $W/root.img
	qemu-img convert -f raw -O vmdk -o subformat=streamOptimized $W/disk.img $W/WavyOS-disk001.vmdk
	rm $W/disk.img
	size=$(stat -c %s $W/WavyOS-disk001.vmdk)
	sed "s/@SIZE@/$size/" /src/build/WavyOS.ovf > $W/WavyOS.ovf
	cd $W
	for f in WavyOS.ovf WavyOS-disk001.vmdk; do echo "SHA256 ($f) = $(sha256sum $f | cut -d' ' -f1)"; done > WavyOS.mf
	tar --format=ustar --owner=0 --group=0 -cf $D/WavyOS.ova WavyOS.ovf WavyOS-disk001.vmdk WavyOS.mf
}
make_iso() {
	mkdir -p $W/iso/boot/grub $W/iso/wavy $W/ram/bin
	cp /bin/busybox.static $W/ram/bin/busybox; cp /src/build/live-init.sh $W/ram/init; chmod 755 $W/ram/init
	(cd $W/ram && find . | cpio -o -H newc --quiet | zstd -q -19) > $W/iso/boot/live.img
	cp /bzImage $W/iso/boot/wavy
	cp -a /rootfs $W/live; printf 'tmpfs\t/tmp\ttmpfs\tnosuid,nodev,mode=1777\t0 0\n' > $W/live/etc/fstab
	mksquashfs $W/live $W/iso/wavy/system.sfs -comp zstd -Xcompression-level 15 -quiet -no-progress
	cat > $W/iso/boot/grub/grub.cfg <<-C
		set timeout=0
		insmod all_video
		set gfxpayload=keep
		menuentry "Wavy OS" {
		  linux /boot/wavy quiet loglevel=3 consoleblank=0 vt.global_cursor_default=0 net.ifnames=0 maxcpus=1 wavy.live
		  initrd /boot/live.img
		}
		menuentry "Wavy OS (text)" {
		  linux /boot/wavy consoleblank=0 net.ifnames=0 maxcpus=1 wavy.live wavy.text
		  initrd /boot/live.img
		}
	C
	grub-mkrescue -o $D/WavyOS.iso $W/iso -- -volid WAVYOS >/dev/null 2>$W/iso.log || { cat $W/iso.log; exit 1; }
}
(make_disk) & a=$!
(make_iso) & b=$!
wait $a; wait $b
cd $D && sha256sum WavyOS.ova WavyOS.iso > SHA256SUMS
