# Builds the finished Wavy OS files: docker build -f build/image.Dockerfile --output dist .
FROM alpine:3.25 AS tools
RUN apk add --no-cache gcc g++ musl-dev linux-headers make pkgconf freetype-dev harfbuzz-dev stb \
    freetype-static harfbuzz-static graphite2-static glib-static pcre2-static gettext-static libpng-static zlib-static brotli-static bzip2-static \
    font-inter font-noto-thai font-jetbrains-mono

FROM tools AS runtime
COPY runtime /src/runtime
RUN make -s -C /src/runtime -j"$(nproc)" OUT=/tmp/b LDMODE=-static-pie LIBS=-lstdc++ all && mkdir /out && cp /tmp/b/wavy /tmp/b/wavy-session /tmp/b/wavy-clock /out/ && strip /out/*

FROM alpine:3.25 AS xhost
RUN apk add --no-cache gcc musl-dev libx11-dev libxtst-dev libxdamage-dev libxfixes-dev
COPY xhost /src/xhost
RUN mkdir /out && gcc -O2 -Wall -D_GNU_SOURCE -fstack-protector-strong -fPIE -pie -Wl,-z,relro,-z,now -s -o /out/wavy-xhost /src/xhost/xhost.c -lX11 -lXtst -lXdamage -lXfixes

# small programs; the pictures are drawn by code during the build, and that program goes into the system too
FROM tools AS pictures
COPY tools /src/tools
RUN mkdir /out && gcc -O2 -Wall -static-pie -fPIE -fstack-protector-strong -Wl,-z,relro,-z,now -s -o /out/wavy-hostclip /src/tools/hostclip.c -lpthread && gcc -O2 -Wall -static-pie -fPIE -fstack-protector-strong -Wl,-z,relro,-z,now -s -o /out/wavy-rootview /src/tools/rootview.c && gcc -O2 -Wall -static-pie -fPIE -fstack-protector-strong -Wl,-z,relro,-z,now -s -o /out/wavy-hostwifi /src/tools/hostwifi.c
RUN gcc -O3 -march=x86-64-v2 -ffast-math -static -s -I/usr/include/stb -o /out/wavy-wallpaper /src/tools/wallpapers.c -lm -lpthread && sh /src/tools/wallpapers.sh /out/wavy-wallpaper /out/wallpapers

FROM tools AS check
COPY --from=runtime /out/wavy /tmp/wavy
COPY system /src/system
COPY tests /src/tests
COPY docs /src/docs
RUN WAVY=/tmp/wavy sh /src/tests/run.sh && touch /passed

FROM tools AS rootfs
COPY --from=wavy-kernel /modules /modules
COPY build/rootfs.sh /src/build/rootfs.sh
COPY rootfs /src/rootfs
COPY --from=runtime /out /out
COPY --from=pictures /out /pictures
COPY --from=xhost /out/wavy-xhost /out/wavy-xhost
COPY --from=pictures /out/wavy-hostclip /out/wavy-hostclip
COPY --from=check /passed /passed
COPY docs /src/docs
COPY system /src/system
RUN sh /src/build/rootfs.sh

FROM alpine:3.25 AS image
RUN apk add --no-cache syslinux mtools dosfstools e2fsprogs sfdisk qemu-img squashfs-tools xorriso grub grub-bios grub-efi busybox-static cpio zstd tar coreutils
COPY --from=wavy-kernel /bzImage /bzImage
COPY --from=rootfs /rootfs /rootfs
COPY build/image.sh build/live-init.sh build/WavyOS.ovf /src/build/
RUN sh /src/build/image.sh

FROM scratch
COPY --from=image /dist /
