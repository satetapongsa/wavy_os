# Third-party components

The code in this repository was written for this project and is under the [MIT licence](LICENSE). The release files `WavyOS.ova` and `WavyOS.iso` also contain software made by others.

| Component | Licence | Source code |
|---|---|---|
| Linux 6.18.71 | GPL-2.0 | https://www.kernel.org |
| Alpine Linux 3.25 packages (busybox, OpenRC, bash, coreutils and others) | Differs by package | https://git.alpinelinux.org/aports |
| VirtualBox Guest Additions | GPL-3.0 | https://www.virtualbox.org |
| Firefox (a trademark of the Mozilla Foundation) and its Thai language pack | MPL-2.0 | https://hg.mozilla.org, https://git.alpinelinux.org/aports |
| Firmware for Wi-Fi adapters (linux-firmware) | Differs by vendor, redistributable | https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git |
| Xvfb, libX11, wpa_supplicant, ALSA | MIT, MIT, BSD-3-Clause, LGPL-2.1-or-later | https://git.alpinelinux.org/aports |
| Syslinux, GRUB | GPL-2.0-or-later, GPL-3.0-or-later | https://git.alpinelinux.org/aports |
| FreeType, HarfBuzz, libpng, zlib, brotli, bzip2, PCRE2 | FTL, MIT, Libpng, Zlib, MIT, bzip2, BSD-3-Clause | https://git.alpinelinux.org/aports |
| GLib, Graphite2 (part of the language runtime) | LGPL-2.1-or-later | https://git.alpinelinux.org/aports |
| stb | MIT or public domain | https://github.com/nothings/stb |
| Inter, Noto and JetBrains Mono fonts | OFL-1.1 | https://github.com/rsms/inter, https://github.com/notofonts, https://github.com/JetBrains/JetBrainsMono |

The kernel source is not modified. Its configuration is in `kernel/wavy.config`, and the build steps are in `build/kernel.Dockerfile`.
The language runtime can be rebuilt with other library versions from `runtime/`. To see the licence of a package on the machine, run `apk info --license <name>`.
