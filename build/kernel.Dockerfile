# Builds the Wavy OS kernel (bzImage) from the kernel.org sources.
FROM debian:trixie-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential bc bison flex libelf-dev libssl-dev xz-utils zstd curl ca-certificates cpio kmod python3
ARG KVER=6.18.71
WORKDIR /src
RUN curl -fsSLO https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-${KVER}.tar.xz \
 && curl -fsSL https://cdn.kernel.org/pub/linux/kernel/v6.x/sha256sums.asc | grep " linux-${KVER}.tar.xz$" | sha256sum -c - \
 && tar xf linux-${KVER}.tar.xz && mv linux-${KVER} linux && rm *.tar.xz
WORKDIR /src/linux
COPY kernel/wavy.config /src/wavy.config
RUN make x86_64_defconfig && ./scripts/kconfig/merge_config.sh -m .config /src/wavy.config && make olddefconfig \
 && for k in DRM_VMWGFX DRM_VBOXVIDEO VBOXGUEST DRM_SIMPLEDRM EXT4_FS E1000 INPUT_EVDEV USB_HID SATA_AHCI RD_ZSTD ISO9660_FS VFAT_FS; do \
      grep -q "^CONFIG_$k=y" .config && echo "ok $k" || echo "MISSING $k"; done
RUN KBUILD_BUILD_USER=wavy KBUILD_BUILD_HOST=wavy-os make -j"$(nproc)" bzImage 2>&1 | tail -5 && test -f arch/x86/boot/bzImage

FROM scratch
COPY --from=build /src/linux/arch/x86/boot/bzImage /bzImage
COPY --from=build /src/linux/.config /kernel.config
