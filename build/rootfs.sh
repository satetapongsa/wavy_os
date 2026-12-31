#!/bin/sh
# Fills /rootfs with the complete Wavy OS system. Runs inside the image build.
set -eu
R=/rootfs
mkdir -p $R/etc/apk
cp /etc/apk/repositories $R/etc/apk/
cp -r /etc/apk/keys $R/etc/apk/
apk --root $R --initdb --no-cache add \
	alpine-base openrc busybox-openrc busybox-mdev-openrc bash bash-completion shadow sudo tzdata ca-certificates \
	coreutils findutils grep sed gawk diffutils patch tar gzip xz zstd zip unzip file less which \
	util-linux util-linux-misc procps-ng psmisc lsof strace e2fsprogs e2fsprogs-extra dosfstools sfdisk partx rsync \
	curl wget git openssh-client-default iproute2 iputils bind-tools nftables iptables \
	wpa_supplicant wireless-regdb iw alsa-utils alsa-lib \
	nano vim htop tmux mandoc python3 gcompat libstdc++ \
	virtualbox-guest-additions virtualbox-guest-additions-openrc virtualbox-guest-additions-x11 ncurses-terminfo-base ncurses kbd kmod \
	firefox xvfb libxtst libxdamage libxfixes font-noto-thai font-inter font-jetbrains-mono font-noto-emoji font-wqy-zenhei font-noto-arabic font-noto-hebrew font-noto-devanagari
cp -r /src/rootfs/. $R/
chmod 755 $R/etc/init.d/wavy-* $R/etc/acpi/PWRF/00000080
chmod 440 $R/etc/sudoers.d/wavy
chmod 644 $R/etc/fstab $R/etc/inittab $R/etc/asound.conf
# the Thai language pack of the browser comes from Mozilla, in the version that Alpine ships; without it the menus are English
mkdir -p $R/usr/lib/firefox/distribution/extensions; pack=$R/usr/lib/firefox/distribution/extensions/langpack-th@firefox.mozilla.org.xpi
wget -q -O $pack "https://releases.mozilla.org/pub/firefox/releases/$(sed -n 's/^Version=//p' $R/usr/lib/firefox/application.ini | head -1)/linux-x86_64/xpi/th.xpi" || { echo "warning: no Thai language pack" >&2; rm -f $pack; }
find $R/usr/lib/firefox/browser/defaults $R/usr/lib/firefox/distribution -type f -exec chmod 644 {} +
# the desktop itself
mkdir -p $R/system/bin $R/system/fonts
cp -r /src/system/. $R/system/
cp "/src/docs/คู่มือภาษา Wavy.md" $R/system/welcome/
cp /out/wavy-xhost /out/wavy-hostclip /pictures/wavy-rootview /pictures/wavy-hostwifi /out/wavy /out/wavy-session /out/wavy-clock /pictures/wavy-wallpaper $R/system/bin/
rm -rf $R/system/wallpapers && cp -r /pictures/wallpapers $R/system/
cp -L /usr/share/fonts/inter/InterVariable.ttf /usr/share/fonts/noto/NotoSansThai-Regular.ttf /usr/share/fonts/noto/NotoSansThai-Medium.ttf /usr/share/fonts/noto/NotoSansThai-SemiBold.ttf /usr/share/fonts/noto/NotoSansThai-Bold.ttf /usr/share/fonts/jetbrains-mono/JetBrainsMono-Regular.ttf /usr/share/fonts/jetbrains-mono/JetBrainsMono-Bold.ttf $R/system/fonts/
chown -R 0:0 $R/system
find $R/system -type d -exec chmod 755 {} + ; find $R/system -type f -exec chmod 644 {} +
chmod 755 $R/system/bin/*
ln -sf /system/bin/wavy $R/usr/bin/wavy
# drivers are part of the kernel, except Wi-Fi; the lists let modprobe and lsmod answer correctly
rel=$(cat /modules/release); mkdir -p $R/lib/modules/$rel
cp -r /modules/. $R/lib/modules/$rel/ && chroot $R depmod $rel
# firmware for the Wi-Fi drivers: only the files that they ask for
mkdir /fw && apk --root /fw --initdb --no-cache --no-scripts --keys-dir /etc/apk/keys --repositories-file /etc/apk/repositories add linux-firmware-mediatek linux-firmware-rtlwifi linux-firmware-rtw88 linux-firmware-rtw89 linux-firmware-ath9k_htc linux-firmware-other >/dev/null
find $R/lib/modules/$rel -name '*.ko*' | sed 's/.*\///; s/\.ko.*//' | while read -r m; do chroot $R modinfo -k $rel -F firmware "$m" 2>/dev/null; done | sort -u | while read -r f; do
	for x in "$f" "$f.zst"; do [ -e "/fw/lib/firmware/$x" ] || continue; mkdir -p "$R/lib/firmware/$(dirname "$x")"; cp -L "/fw/lib/firmware/$x" "$R/lib/firmware/$x"; done; done
echo "firmware: $(find $R/lib/firmware -type f | wc -l) files, $(du -sh $R/lib/firmware | cut -f1); modules: $(du -sh $R/lib/modules | cut -f1)"; rm -rf /fw
grep -q "^ENCRYPT_METHOD" $R/etc/login.defs || echo "ENCRYPT_METHOD SHA512" >> $R/etc/login.defs   # a method that the C library can check
# users: root is locked, the desktop user has administrator rights through sudo
chroot $R addgroup -g 1000 wavy
chroot $R adduser -D -u 1000 -G wavy -s /bin/bash -g "Wavy" wavy
for g in wheel video input audio dialout cdrom; do chroot $R addgroup wavy $g; done
chroot $R sh -c "getent group vboxsf >/dev/null && addgroup wavy vboxsf || true"
chroot $R passwd -l root >/dev/null 2>&1 || true
ln -sf /usr/share/zoneinfo/Asia/Bangkok $R/etc/localtime
echo Asia/Bangkok > $R/etc/timezone
# services
on() { chroot $R rc-update -q add "$1" "$2"; }
for s in devfs dmesg mdev hwdrivers; do on $s sysinit; done
for s in hwclock sysctl hostname bootmisc syslog seedrng localmount root fsck wavy-memory wavy-devices; do on $s boot; done
for s in networking acpid crond ntpd virtualbox-guest-additions wavy-grow wavy-preload; do on $s default; done
for s in mount-ro killprocs savecache; do on $s shutdown; done
sed -i 's/^#\?rc_parallel=.*/rc_parallel="NO"/; s/^#\?rc_logger=.*/rc_logger="NO"/' $R/etc/rc.conf
sed -i 's/^#\?clock=.*/clock="UTC"/' $R/etc/conf.d/hwclock
echo 'NTPD_OPTS="-N -p pool.ntp.org"' > $R/etc/conf.d/ntpd
echo 'kill_delay="1"' > $R/etc/conf.d/killprocs   # time for programs to save and stop
printf 'kernel.printk = 3 4 1 3\nvm.swappiness = 100\nvm.page-cluster = 0\nvm.vfs_cache_pressure = 50\nvm.dirty_background_bytes = 67108864\nvm.dirty_bytes = 268435456\nvm.min_free_kbytes = 65536\nvm.watermark_scale_factor = 400\nfs.inotify.max_user_watches = 262144\nnet.ipv4.ping_group_range = 0 2147483647\n' > $R/etc/sysctl.d/90-wavy.conf
mkdir -p $R/boot $R/media $R/mnt $R/run $R/tmp
rm -rf $R/var/cache/apk/* $R/dev/*
