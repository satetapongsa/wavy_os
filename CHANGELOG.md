# Changelog

All notable changes to this project are listed here.
Format: [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) · Versions: [SemVer](https://semver.org/).

## [Unreleased]

### Added
- Files: the whole file system, hidden files, search through all subfolders, details with owner and rights, sorting, typed paths, ZIP, tar and single compressed files, deleting for good, and a read-only administrator view
- Wi-Fi scanner: networks around with channel, signal over time, protection and a picture of the air; a helper for Windows feeds it in VirtualBox
- Network Test: download and upload speed, ping with jitter and lost packets to your router or a host you choose, and a live watch of the latency
- Downloads: fetch several files at once into a holding folder, check each one there (real type against its name, whether it is a program, a script, an archive or has macros, size and SHA-256), and move it into Downloads only when you keep it
- `fs.scan`, `fs.info` and `fs.chmod` in the language
- Size of menus, text and windows for the whole system, from 0% to 200%, in Settings > Display
- Terminal text size with `Ctrl` and `+`, `-` or `0`, from the menu, or with `Ctrl` and the mouse wheel
- Icon sizes and Settings in the right-click menu of the desktop
- Num Lock switches the number pad; Num Lock and Caps Lock show a note and light their lamps
- Tab and Shift+Tab move between text boxes
- Language guide in English

### Changed
- Network settings: each Wi-Fi network shows its band (2.4 / 5 / 6 GHz)
- The normal size of menus, text and icons is 25% larger
- The appliance has 4 processors, 10 GB of memory and a 30 GB disk
- Drawing is shared between processors, and only the part of a window that changed is painted again
- Copying and moving files no longer stops the desktop
- The browser uses more memory for pages when the machine has more than 7 GB
- Programs run on all processors except the last, which keeps the clock of the machine steady under Hyper-V
- README and third-party list are in English and name the author

### Fixed
- The whole system stopped answering when memory was full; now the largest program ends and the desktop stays
- The picture could stay skewed after the size of the VirtualBox window changed
- Web pages with movement were slow: the screen driver now writes to the screen memory in larger pieces
- Part of a window's old shadow stayed on the screen when another window came to the front

## [1.0.0] - 2026-12-26

### Added
- Wavy programming language with Thai and English keywords, and a guide whose examples are tested
- Desktop with windows, dock, search, menus, light and dark mode, and 13 apps
- Full Linux system with a terminal, package manager and container support
- VirtualBox appliance (`WavyOS.ova`) and live CD (`WavyOS.iso`)
- Screen size follows the VirtualBox window; the disk grows to its full size on first start
- Random use tests that look for crashes
- Web browser: Firefox inside a Wavy window, with Thai keyboard, shared clipboard and window controls in its tab strip
- Code editor with folders, tabs, colours for 25 languages, search, replace, run and a terminal
- Sign-in screen with a password, log out at the top right, lock screen and automatic lock
- Themes with wallpapers drawn by code, and new pictures on request
- Network page: wired connection through VirtualBox, Wi-Fi with USB adapters
- Sound with volume keys and a slider, text clipboard shared with the host computer, compressed memory

### Changed
- Window controls sit at the right of the title bar
- The appliance uses one processor, the VBoxSVGA graphics controller and the ICH AC97 sound card
- The light web reader is now called Reader

### Fixed
- Kernel could hang at start with more than one processor
- Crashes when a window was scaled at the edge of the picture or closed while moving
- Disk was not closed cleanly at shutdown
- The machine stood still for seconds at a time when VirtualBox runs next to Hyper-V
- A restart could crash the kernel because of the emulated Intel HD Audio and VMSVGA devices; the appliance no longer uses them
- The appliance was imported without a connection to the speakers of the host
- The screen did not follow the window size with the VBoxSVGA graphics controller

### Security
- The desktop runs as a normal user; the root part accepts only a short list of requests
- Passwords are stored with bcrypt, wrong tries make the next ones wait, and `sudo` asks once a password is set
- Root login is locked and no network service listens

[Unreleased]: https://github.com/satetapongsa/wavy_os/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/satetapongsa/wavy_os/releases/tag/v1.0.0
