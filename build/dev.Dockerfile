# Toolchain image used to build and test the Wavy runtime.
FROM alpine:3.25
RUN apk add --no-cache gcc musl-dev linux-headers make freetype-dev harfbuzz-dev stb \
    font-inter font-noto-thai font-jetbrains-mono python3 gdb
WORKDIR /w
