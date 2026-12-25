# Changelog

All notable changes to this project are listed here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) · Versions: [SemVer](https://semver.org/).

## [Unreleased]

### Added
- Wavy programming language with Thai and English keywords, and a guide whose examples are tested
- Desktop with windows, dock, search, menus, light and dark mode, and 13 apps
- Full Linux system with a terminal, package manager and container support
- VirtualBox appliance (`WavyOS.ova`) and live CD (`WavyOS.iso`)
- Screen size follows the VirtualBox window; the disk grows to its full size on first start
- Random use tests that look for crashes

### Fixed
- Kernel could hang at start with more than one processor
- Crashes when a window was scaled at the edge of the picture or closed while moving
- Disk was not closed cleanly at shutdown

### Security
- The desktop runs as a normal user; the root part accepts only the words `poweroff` and `reboot`
- Root login is locked and no network service listens
