# Wavy OS: Progress

> Last updated: 2026-12-26

**What it is:** a Linux operating system for Oracle VirtualBox whose desktop and apps are written in its own language, Wavy.

## Done (the project can do this now)
- [x] Wavy language with Thai and English keywords, language guide and tests (2026-12-26)
- [x] Desktop, 13 apps, light and dark mode, Thai keyboard (2026-12-26)
- [x] Terminal that runs ordinary Linux programs: bash, vim, htop, tmux, gcc, Docker (2026-12-26)
- [x] VirtualBox appliance with permanent storage, and a live CD for BIOS and EFI (2026-12-26)
- [x] Screen follows the VirtualBox window, shared folders, clean shutdown, recovery after a crash (2026-12-26)

## Planned
- [ ] Sound in the apps (the sound card itself works)
- [ ] Clipboard shared with the host computer

## Known issues
- The web app is a simple reader: no JavaScript, logins or video
- `sudo` asks for no password until the user sets one (see README)
- Drivers are part of the kernel, so `lsmod` prints an error

## Health
| Check | Status | Last run |
|---|---|---|
| Language tests and guide examples | pass | 2026-12-26 |
| Random use sessions | pass | 2026-12-26 |
| Secrets scan | clean | 2026-12-26 |

## Tech stack
- Runtime: C, FreeType, HarfBuzz
- Desktop and apps: Wavy
- System: Linux 6.18, Alpine Linux 3.25 packages
- Build: Docker

## How to run
See [README.md](README.md).
