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
 && grep -oE '^CONFIG_[A-Za-z0-9_]+=[ym]' /src/wavy.config | while read -r k; do grep -qx "$k" .config || echo "MISSING $k"; done
COPY kernel/*.patch /src/patches/
RUN for p in /src/patches/*.patch; do patch -p1 < "$p" || exit 1; done
RUN KBUILD_BUILD_USER=wavy KBUILD_BUILD_HOST=wavy-os make -j"$(nproc)" bzImage modules 2>&1 | tail -5 && test -f arch/x86/boot/bzImage
# Nearly everything is built in; Wi-Fi drivers are modules. The lists also tell modprobe what is built in
RUN make INSTALL_MOD_PATH=/tmp/m INSTALL_MOD_STRIP=1 modules_install >/dev/null && mkdir /mod && cp -r /tmp/m/lib/modules/*/. /mod/ && rm -f /mod/build /mod/source \
 && find /mod -name '*.ko*' | wc -l && du -sh /mod && cat include/config/kernel.release > /mod/release

FROM scratch
COPY --from=build /src/linux/arch/x86/boot/bzImage /bzImage
COPY --from=build /src/linux/.config /kernel.config
COPY --from=build /mod /modules
