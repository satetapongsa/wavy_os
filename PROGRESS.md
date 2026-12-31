# Wavy OS: Progress

> Last updated: 2027-01-01

**What it is:** a Linux operating system for Oracle VirtualBox whose desktop and apps are written in its own language, Wavy.
**Author:** Satetapong Sanguansuk ([@satetapongsa](https://github.com/satetapongsa)), Thailand

## Done (the project can do this now)
- [x] Wavy language with Thai and English keywords, language guide and tests (2026-12-26)
- [x] Desktop, apps, light and dark mode, Thai keyboard (2026-12-26)
- [x] Terminal that runs ordinary Linux programs: bash, vim, htop, tmux, gcc, Docker (2026-12-26)
- [x] VirtualBox appliance with permanent storage, and a live CD for BIOS and EFI (2026-12-26)
- [x] Screen follows the VirtualBox window, shared folders, clean shutdown, recovery after a crash (2026-12-26)
- [x] Web browser (Firefox) in a Wavy window (2026-12-26)
- [x] Code editor with folders, tabs, search and a terminal (2026-12-26)
- [x] Sign-in with a password, log out, lock (2026-12-26)
- [x] Themes and wallpapers drawn by code (2026-12-26)
- [x] Network page for wired and USB Wi-Fi connections (2026-12-26)
- [x] Sound, shared clipboard, compressed memory (2026-12-26)
- [x] Size of menus and text from 0% to 200%, terminal zoom, icon sizes, Num Lock and Caps Lock (2026-12-26)
- [x] Several processors without pauses under Hyper-V (2026-12-26)
- [x] Files with the whole file system, hidden files, deep search, rights and administrator view (2026-12-31)
- [x] Wi-Fi scanner with a helper for Windows (2026-12-31)
- [x] Smoother drawing, and 10 GB of memory (2026-12-31)

## Planned
- [ ] Files and pictures on the shared clipboard (text works)

## Known issues
- A virtual machine cannot see the Wi-Fi card of the host; connecting to Wi-Fi networks needs a USB adapter, and the scanner needs that or the helper in `tools/host`
- With Hyper-V active on the host, a busy last processor stops the clock of VirtualBox; the system keeps that one free, so programs get one processor less
- The Intel HD Audio and the VMSVGA graphics that VirtualBox emulates can each crash the kernel after a restart; the appliance uses ICH AC97 and VBoxSVGA
- No USB Wi-Fi adapter was at hand: Wi-Fi was tested with simulated radios

## Health
| Check | Status | Last run |
|---|---|---|
| Language tests and guide examples | pass | 2027-01-01 |
| Files, Wi-Fi scanner, administrator view, sign-in and repaint tests | pass | 2027-01-01 |
| Random use sessions | pass | 2027-01-01 |
| Memory used up on purpose, in VirtualBox with 2 GB | desktop stays | 2027-01-01 |
| 30 restarts of the appliance in a row | pass | 2026-12-26 |
| Secrets scan | clean | 2026-12-26 |

## Tech stack
- Runtime: C, FreeType, HarfBuzz
- Desktop and apps: Wavy
- System: Linux 6.18, Alpine Linux 3.25 packages
- Build: Docker

## How to run
See [README.md](README.md).
