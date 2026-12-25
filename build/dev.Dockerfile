# Toolchain image used to build and test the Wavy runtime.
FROM alpine:3.25
RUN apk add --no-cache gcc musl-dev linux-headers make freetype-dev harfbuzz-dev stb \
    font-inter font-noto-thai font-jetbrains-mono python3 gdb pkgconf \
    freetype-static harfbuzz-static graphite2-static glib-static pcre2-static gettext-static libpng-static zlib-static brotli-static bzip2-static g++ \
    libx11-dev libxtst-dev libxdamage-dev libxfixes-dev
WORKDIR /w
