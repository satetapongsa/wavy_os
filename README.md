# Wavy OS

A Linux operating system for Oracle VirtualBox with its own programming language, **Wavy**.
The desktop and its built-in apps are written in that language, and the terminal runs ordinary Linux commands and programs.

Made in Thailand by **Satetapong Sanguansuk** ([@satetapongsa](https://github.com/satetapongsa)).

[Download the latest release](https://github.com/satetapongsa/wavy_os/releases/latest)

![Desktop](docs/images/desktop.png)
![Terminal](docs/images/terminal.png)

## Features

- **Full Linux system**: kernel 6.18, packages through `apk`, with bash, git, python, ssh, vim, htop and tmux included. Docker can be installed.
- **Web browser**: Firefox in a Wavy window, with sign-ins, video and Thai typing.
- **Code editor**: folders, tabs, colours for 25 languages, search and replace, and a terminal in the same window. Press `F5` to run.
- **Password sign-in**: set a password on the first start. Log out is at the top right of the screen.
- **Themes**: 14 wallpapers drawn by code. The system colours follow the picture, and you can have new pictures drawn on the machine.
- **Network**: uses the internet connection of the host computer right away. Wi-Fi works with a USB adapter.
- **Files**: the whole file system from `/`, hidden files, search through all subfolders, owners and rights, ZIP and tar archives, and a read-only administrator view for the folders of the system.
- **Wi-Fi scanner**: every network around with its channel, signal in dBm, protection and a picture of the air. In a virtual machine it needs a small helper on Windows or a USB adapter ([how](#wi-fi-scanner)).
- **More apps**: notes, a studio for writing apps, terminal, calendar, photos, paint, calculator, clock, the 2048 game, a system monitor, a light web reader and settings.
- **The Wavy language**: write with English or Thai keywords, and use your own apps on the machine at once ([language guide](docs/language-guide.md)).
- **Low memory use**: about 200 MB after start. Memory of programs that are not in use is compressed.
- **English and Thai**: the system starts in Thai. To switch, open the settings app (the gear in the dock), choose the page `ภาษาและแป้นพิมพ์` (Language & Keyboard) and select English.

## Install in VirtualBox

You need VirtualBox 7 or later and a 64-bit (x86-64) computer.

**To install it permanently**, use `WavyOS.ova`:

1. Double-click `WavyOS.ova`, or choose File > Import Appliance.
2. Click Finish, then Start.

**To try it without saving anything**, use `WavyOS.iso`:

1. Create a new machine of type Linux, Other Linux (64-bit), with at least 2048 MB of memory and 2 to 4 processors.
2. Set Settings > Display > Graphics Controller to VBoxSVGA, and Settings > Audio > Audio Controller to ICH AC97. The VMSVGA and Intel HD Audio devices of VirtualBox can make the system hang on a restart.
3. Insert `WavyOS.iso` as the disc and click Start.

Check your downloads against `SHA256SUMS`.

### Processors, memory and disk

`WavyOS.ova` uses 4 processors, 10 GB of memory and a disk that grows as you use it, up to 30 GB. You can change the first two in Settings > System while the machine is off:

- **Processors:** programs use all of them except the last, which keeps the clock of the machine steady. When Hyper-V is active on Windows (WSL and Docker use it too), VirtualBox would otherwise stop that clock for seconds at a time. `nproc` therefore shows 3 of 4.
- **Memory:** 10 GB suits a computer with 16 GB or more; close other large programs, such as Docker Desktop, before you start the machine. With 24 GB or more you can choose 12 GB. On a smaller computer choose 4 GB; 2 GB is enough for the desktop. The browser uses more memory for its pages when there is more.

## Getting started

On the first start the system asks you to set a password. You can skip this. The user of the machine is called `wavy`.
With a password, the machine asks for it at start and after you log out, and `sudo` asks for the same one. Without a password, `sudo` works without asking.
You can change or remove the password in Settings > Account & Password.

### Internet

VirtualBox passes the connection of the host to the machine as a wired NAT network, whether the host itself uses Wi-Fi or a cable. It works without any setup.
A virtual machine cannot see the Wi-Fi card of a laptop. To choose Wi-Fi networks inside Wavy OS, plug in a USB Wi-Fi adapter, select it in the VirtualBox menu Devices > USB, then open Settings > Network.

### Wi-Fi scanner

A virtual machine cannot use the Wi-Fi card of Windows, but Windows can tell it what it hears. Start the machine with `tools/host/start-wavy.cmd` instead of the VirtualBox window. It opens the machine named `Wavy OS` together with a helper that passes on the names, channels and signal levels of the networks around, never a password, and that ends with the machine.
If Windows refuses, turn on Settings > Privacy & security > Location. With a USB adapter no helper is needed, and you can also connect from inside.

### Files

| Keys | Action |
|---|---|
| `Ctrl+H` | Show or hide hidden files |
| `Ctrl+L` | Type a path |
| `Ctrl+F` | Search here; the button beside it searches all subfolders |
| `Ctrl+I`, `Alt+Enter` | Details, owner and rights |
| `Alt+Left`, `Alt+Right`, `Alt+Up` | Back, forward, folder above |
| `Delete`, `Shift+Delete` | Move to the Trash, delete for good |

### More programs

For example:

```sh
sudo apk add -U nodejs gcc musl-dev
sudo apk add docker && sudo rc-service docker start
```

### Size of menus, text and icons

Open Settings > Display and move "Menu and text size" between 0% and 200%. It changes the menus, text and windows of the whole system.
100% is the normal size and 200% is twice that. 0% is the smallest size that can still be read, 60% of normal. A small screen limits the largest size, and Settings shows that limit.

Right-click the desktop to choose the size of the icons or to open Settings.

### Keyboard shortcuts

| Keys | Action |
|---|---|
| `Alt+Space` | Search apps and files |
| `Alt+Tab` | Switch between apps |
| `F3` | Show all windows |
| `F4` | Show all apps |
| `Ctrl+Space` or `Alt+Shift` | Switch between Thai and English typing |
| `Ctrl+N` `Ctrl+W` `Ctrl+M` `Ctrl+Q` | New, close, minimise and quit |
| `Ctrl` and `+`, `-` or `0` | Larger, smaller or normal text in the terminal and the code editor |
| `Num Lock` | Switch the number pad between numbers and arrows |
| `Tab`, `Shift+Tab` | Next and previous text box; in the terminal, Tab completes names |
| `Cmd+L` | Lock the screen (`Cmd` is the Windows key) |
| `Print Screen` | Save a picture of the screen |

In the terminal, add `Shift`, as in `Ctrl+Shift+W`, because `Ctrl` belongs to the Linux programs.

If the desktop cannot start, the system switches to a text console. The log is in `/var/log/wavy.log`.

## Build it yourself

You only need Docker. The first build takes a long time because it compiles the kernel.

```sh
docker build -f build/kernel.Dockerfile -t wavy-kernel .
docker build -f build/image.Dockerfile --output dist .
```

This creates `dist/WavyOS.ova` and `dist/WavyOS.iso`. The language tests run first, and no files are created if they fail.

## Project layout

| Folder | Contents |
|---|---|
| `runtime/` | The Wavy language runtime, drawing and hardware access, written in C |
| `xhost/` | Shows X11 programs such as the browser in Wavy windows |
| `tools/` | The wallpaper generator, the clipboard shared with the host, the reader for the administrator view of Files, and the Wi-Fi helper for Windows with its counterpart inside |
| `system/` | The desktop, apps and libraries, written in Wavy |
| `kernel/` | Kernel configuration |
| `rootfs/` | System configuration files |
| `build/` | Build steps for the kernel, the disk and the release files |
| `tests/` | Language tests and random use tests of the desktop |
| `docs/` | Guides |

## Security

- The desktop and the apps run as a normal user, not as the administrator.
- The root account is locked, and no service accepts connections from outside.
- Passwords are stored with bcrypt, and repeated wrong tries make you wait.
- The part with administrator rights accepts only a fixed list of requests, such as shutting down, checking a password and joining Wi-Fi.
- The administrator view of Files asks for your password when there is one. Its helper can list folders and read files, and cannot change anything.
- The clipboard is shared with the host. You can turn this off in the VirtualBox menu Devices > Shared Clipboard.

## Author

Created by **Satetapong Sanguansuk**, a developer from Thailand. GitHub: [@satetapongsa](https://github.com/satetapongsa)

## Licence

The code in this repository is under the [MIT licence](LICENSE).
Wavy OS also uses the Linux kernel and packages from Alpine Linux. They are listed with their licences in [THIRD_PARTY.md](THIRD_PARTY.md).
