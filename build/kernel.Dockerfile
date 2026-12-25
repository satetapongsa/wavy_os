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
 && grep -oE '^CONFIG_[A-Z0-9_]+=y' /src/wavy.config | while read -r k; do grep -qx "$k" .config || echo "MISSING $k"; done
RUN KBUILD_BUILD_USER=wavy KBUILD_BUILD_HOST=wavy-os make -j"$(nproc)" bzImage 2>&1 | tail -5 && test -f arch/x86/boot/bzImage
# Programs ask modprobe for drivers; this list tells it that they are all built in
RUN mkdir /mod && make modules.builtin modules.builtin.modinfo >/dev/null 2>&1; ls modules.builtin* ; cp modules.builtin modules.builtin.modinfo /mod/ && : > /mod/modules.order && wc -l /mod/modules.builtin && cat include/config/kernel.release > /mod/release

FROM scratch
COPY --from=build /src/linux/arch/x86/boot/bzImage /bzImage
COPY --from=build /src/linux/.config /kernel.config
COPY --from=build /mod /modules
