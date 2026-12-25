# ส่วนประกอบจากผู้อื่น

โค้ดในคลังนี้เขียนขึ้นใหม่ทั้งหมดและใช้สัญญาอนุญาต [MIT](LICENSE) ส่วนไฟล์ `WavyOS.ova` และ `WavyOS.iso` ที่สร้างออกมามีซอฟต์แวร์ของผู้อื่นรวมอยู่ด้วย

| ส่วนประกอบ | สัญญาอนุญาต | ซอร์สโค้ด |
|---|---|---|
| Linux 6.18.71 | GPL-2.0 | https://www.kernel.org |
| แพ็กเกจของ Alpine Linux 3.25 (busybox, OpenRC, bash, coreutils และอื่น ๆ) | ต่างกันไปตามแพ็กเกจ | https://git.alpinelinux.org/aports |
| VirtualBox Guest Additions | GPL-3.0 | https://www.virtualbox.org |
| Syslinux, GRUB | GPL-2.0-or-later, GPL-3.0-or-later | https://git.alpinelinux.org/aports |
| FreeType, HarfBuzz, libpng, zlib, brotli, bzip2, PCRE2 | FTL, MIT, Libpng, Zlib, MIT, bzip2, BSD-3-Clause | https://git.alpinelinux.org/aports |
| GLib, Graphite2 (รวมอยู่ในตัวรันภาษา) | LGPL-2.1-or-later | https://git.alpinelinux.org/aports |
| stb | MIT หรือสาธารณสมบัติ | https://github.com/nothings/stb |
| ฟอนต์ Inter, Noto Sans Thai, JetBrains Mono | OFL-1.1 | https://github.com/rsms/inter, https://github.com/notofonts, https://github.com/JetBrains/JetBrainsMono |

เคอร์เนลไม่ได้ถูกแก้ไขโค้ด ค่าตั้งที่ใช้อยู่ใน `kernel/wavy.config` และขั้นตอนสร้างอยู่ใน `build/kernel.Dockerfile`
ตัวรันภาษาสร้างใหม่กับไลบรารีรุ่นอื่นได้จาก `runtime/` ดูสัญญาอนุญาตของแพ็กเกจในเครื่องด้วย `apk info --license <ชื่อ>`
