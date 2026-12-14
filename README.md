# fldesktop

A lightweight Wayland desktop built with the [FLTK](https://www.fltk.org) 1.4 toolkit.

| Component | What it is |
|-----------|------------|
| **fl-wm** | Stacking Wayland compositor on wlroots (0.18 – 0.20) with server-side decorations, key bindings, an Alt+Tab window switcher, window snapping, layer-shell, session locking (also ext-session-lock for swaylock), workspaces (ext-workspace-v1) and X11 programs through Xwayland |
| **fl-lock** | Screen locker: clock, user picture, PAM password check, on-screen keyboard; locks on Super+L, after an idle time and before suspend |
| **fl-panel** | Taskbar: application button, quick launch, workspace pager, window list, network (a popup with Wi-Fi networks, wired devices and VPNs), volume, Bluetooth, printing, battery (UPower: time left, power modes, low battery warnings), calendar clock, notification history, power menu; right-click menus on everything; mounts drives as they are plugged in (UDisks2); volume, brightness and media keys with an on-screen display, a now playing row (MPRIS) and a brightness slider; optional weather (Open-Meteo) and system monitor applets; an indicator while the camera or microphone is in use; Do Not Disturb for an hour or until tomorrow |
| **fl-launcher** | Searchable application menu with categories and recently used apps (Super+Space); lock, log out, suspend, restart and shut down buttons; right-click an app for its actions, quick launch and the desktop |
| **fl-desktop** | Wallpaper and desktop icons for the XDG desktop folder, with drag and drop and icon zoom |
| **fl-greet** | Graphical greeter for [greetd](https://sr.ht/~kennylevinsen/greetd/), with an on-screen keyboard; its look and user list are set in Settings > Login Screen |
| **fl-settings** | Settings center: search across all pages down to single settings, a Privacy page (recent files, camera and microphone indicator), appearance (accent color presets or a custom color, widget styles: GTK+, Gleam, Plastic, Oxy, classic FLTK, Flat, Rounded, Retro, wallpaper gallery), screen lock, panel, notifications, language & region, default apps, input (keyboard, shortcuts, mouse & touchpad, tablet & pen as tabs), displays (with Night Light), sound, printers, Bluetooth, power, removable drives, network, proxy, firewall, date & time, software updates, users (add, remove and change accounts: account type, password, picture, groups, automatic login), login screen; Sharing (the computer's name, network discovery with Avahi and the services it announces), the GnuPG passphrase prompt, spell checking languages |
| **fl-term** | Terminal emulator (libvterm): split panes (Ctrl+Shift+E/O), search in the scrollback (Ctrl+Shift+F), profiles, tabs (drag to reorder, out into a new window or onto another fl-term window, right-click to rename, duplicate, close others), optional menu bar, translucent background, scrollback, true colour, mouse, bracketed paste; saved SSH connections (and `~/.ssh/config` hosts) with port forwards, jump hosts, key setup and sshfs browsing |
| **fl-files** | File manager: icon, compact and details views, a split view (F4), batch rename with a pattern and a preview, permissions, group and recursive changes in Properties, Open as Administrator (pkexec) with zoom (16–256 px, slider in the status bar) and per-folder memory, folder tree, bookmarks, thumbnails, trash, background copy/move, tabs (drag them out into a new window or onto another Files window, history included), an optional menu bar, drag and drop with the dragged icons and their number under the pointer, folders that open when you hover them and scrolling at the edges (also onto the sidebar, the folder tree and the desktop), drives through UDisks2 (mount, unlock, eject), network shares, phones and cameras through GVfs (SMB, SFTP, FTP, WebDAV, NFS, MTP; Connect to Server, network browsing), and a search for files and folders by name, text, date and size |
| **fl-edit** | Tabbed text editor (tabs you can drag and right-click) with syntax highlighting for 27 languages, color themes, bracket matching, find/replace and auto-indent, language servers (diagnostics, completion, go to definition), a minimap, multiple carets (Ctrl+D, Alt+click or Ctrl+Alt+click) and reopening the last session; spell checking (enchant: misspelt words in prose and comments underlined, suggestions on right-click) |
| **fl-calc** | Basic and scientific calculator with history and memory |
| **fl-view** | Image viewer: zoom, rotate, slideshow, animated GIFs, a thumbnail strip, EXIF information (and upright photos), crop and resize with saving to PNG or JPEG |
| **fl-web** | Web browser on WPE WebKit: reader mode (F9), saved logins in the keyring with a Saved Passwords list, ad and tracker blocking (EasyList, EasyPrivacy) with per-site exceptions, tabs (drag, right-click, reopen closed ones), private windows, developer tools (F12), full screen, an optional menu bar, page right-click menus, an address bar that searches and completes from bookmarks and history, downloads, find in page, zoom, bookmarks and history, the pages' password, file, permission and notification requests |
| **fl-dillo** *(optional)* | Dillo 3.3 rebuilt from its upstream source with FLTK 1.4 and patched to follow the desktop's colours, accent and widget style; a small, fast browser. Package `fldesktop-dillo`, not installed with the desktop |
| **fl-netsurf** *(optional)* | A light browser: NetSurf's engine (HTML, CSS, basic JavaScript) with fldesktop's own FLTK front end: tabs, an address bar that searches, find in page, zoom, downloads. Package `fldesktop-netsurf`, not installed with the desktop |
| **fl-media-player** | Video and music player on GStreamer (formerly fl-video): a playlist sidebar (reorder, shuffle, repeat, M3U/PLS), music with cover art and tags, subtitles, track selection, speed, screenshots, resume; MPRIS for the panel and media keys; web videos through its own up-to-date yt-dlp and QuickJS-ng |
| **fl-docs** | Document viewer: PDF (poppler), EPUB e-books, OpenDocument text, Markdown and comic books (.cbz); continuous pages with thumbnails, fit width/page and zoom, search with highlights, printing through CUPS with page ranges and two-sided printing, password protected documents |
| **fl-archive** | Archive manager (libarchive): browse, extract, create and change zip, 7z and tar archives, encrypted zip, Extract Here / Compress in fl-files |
| **fl-snip** | Snipping tool: a rectangle, a freeform shape, a window or the whole screen, chosen on a frozen picture of the screen with a magnifier; an editor with pen, highlighter, arrows, shapes, text, pixelate and crop; copy, save, print; quick snips for the Print keys; screen recording to WebM through the ScreenCast portal |
| **fl-webcam** | Camera app on GStreamer: live preview, photos, video recording with sound, self-timer, camera and resolution choice |
| **fl-taskmgr** | Task manager: processes (end, kill, priority, tree view) and CPU, memory, network and disk graphs (Ctrl+Shift+Escape) |
| **fl-sysinfo** | System information: computer and firmware, processor (cores, speeds, caches, mitigations), memory, graphics and outputs, disks and file systems, network interfaces, PCI and USB devices, batteries, temperatures and fans; copy or save it as a report; the OpenGL and Vulkan renderers (mesa-utils, vulkan-tools) |
| **fl-disks** | Disk and partition manager on parted: new GPT or MBR tables, create, delete, format (ext4, Btrfs, XFS, FAT32, exFAT, NTFS, swap), resize and move partitions, names and flags, a partition bar with the used space, drive health (SMART), backing a disk up to an image and writing images to USB sticks; warns first and asks again before anything that erases data |
| **fl-paint** | Drawing program: brush, eraser, lines, rectangles and ellipses (outlined or filled), fill, text, a selection with copy, cut, paste and crop, a colour picker, layers with opacity, undo, zoom, resize, rotate and flip; PNG, JPEG, BMP and GIF in, PNG out |
| **fl-scan** | Scanning with SANE (scanimage): preview, an area to scan, the glass or the document feeder, pages reordered and saved as one PDF or as PNG pictures |
| **fl-remote** | Remote desktop: saved VNC and RDP connections; VNC in a window of its own (its own RFB client, VNC passwords, scaling, clipboard text, Ctrl+Alt+Delete), RDP through FreeRDP; computers on the network that offer VNC or RDP (mDNS) |
| **fl-ai-chat** *(optional)* | AI client: cloud APIs (OpenAI, Claude, DeepSeek, Gemini, OpenRouter, Mistral, Groq, any OpenAI-style service), the AI Horde, BeaverNet, and local KoboldCpp, llama.cpp/Ollama, Automatic1111/Forge and ComfyUI; streamed replies with folded thinking, versions of each reply, pictures, recordings and documents attached where the service takes them; pictures, music (ComfyUI workflows) and speech; a character card mode (V1/V2/V3 PNG and JSON cards, lorebooks, a persona, “Write mine”) for character chat and role-play; keys in the keyring. Package `fldesktop-ai-chat`, not installed with the desktop |
| **fl-youtube** *(optional)* | YouTube viewer: search, channels and playlists as grids of thumbnails, channels followed on the computer (their public feeds, no account), a history; plays in fl-media-player and downloads video or sound, with the media player's own yt-dlp and QuickJS-ng. Package `fldesktop-youtube`, not installed with the desktop |
| **fl-keyring** | Passwords and keys: the passwords in the Secret Service (GNOME Keyring, KeePassXC) shown, copied, changed, added and deleted, keyrings locked and unlocked; SSH keys (generate, copy, passphrase, delete) and GPG keys (generate, import, copy, delete) |
| **pinentry-fldesktop** | GnuPG's passphrase prompt: quality of new passphrases, repeat, and passphrases kept in the password manager when gpg-agent allows it |
| **fl-logs** | Log viewer: the systemd journal (system or user, by boot or time) or the syslog and OpenRC files in /var/log; priority colours, filters by priority, program and text, following new entries, all fields of an entry, saving as text |
| **fl-services** | Services of systemd or OpenRC: start, stop, restart, enable, disable (through polkit), state and status; systemd user services |
| **fl-fonts** | Fonts: every family and style previewed with any text and size, monospace and own fonts filters, installing font files for yourself and removing them |
| **fl-clock** | World clocks, alarms (repeat on days, snooze, ringing also when closed), a timer and a stopwatch with laps |
| **Games** | FLTK's own Blocks, Checkers and Sudoku (Arch: the `fltk` package; Debian: `fltk1.4-games`, whose `/usr/games/flblocks` and its own menu entries ours replace) get menu entries and start through `fl-fltk-run`, which passes the desktop's colours and widget style as FLTK's `-scheme`/`-bg`/`-bg2`/`-fg` switches; the colours they draw themselves (boards, pieces) stay their own |
| **fl-eyes** | A pair of eyes in the desktop's colours that follow the pointer, anywhere on screen under fl-wm; a toy with no menu entry (run `fl-eyes`) |
| **fl-welcome** | First-login tour: light or dark, accent colour, wallpaper, panel position, keyboard layout and Flathub |
| **fl-mixer** | PipeWire volume mixer: applications, devices, ports, card profiles, level meters |
| **fl-network** | NetworkManager settings: wired and Wi-Fi devices, saved connections, IPv4/IPv6 editor, WireGuard and plugin VPNs (wg-quick / .ovpn import); VPN switch in the panel |
| **fl-cliphist** | Clipboard history: texts and images, pins, a list in the panel; password managers' copies are not kept |
| **fl-polkit-agent** | Password dialog for polkit (administrator actions) |
| **fl-nightlight** | Night light: warmer screen colours from sunset to sunrise, at set hours or always (wlr-gamma-control); a toggle in the panel |
| **fl-osk** | On-screen keyboard (Wayland virtual-keyboard protocol) |
| **fl-charmap** | Unicode character map with search by name |
| **fl-notifyd** | Notification server (org.freedesktop.Notifications): popups with actions, history and do not disturb in the panel |
| **xdg-desktop-portal-fl** | Portal backend: file chooser, open with, settings, screenshot, access, account, notification, wallpaper, screen casting (PipeWire), remote desktop, inhibit, background (autostart), global shortcuts and print portals for Flatpak and portal aware apps |
| **fl-printers** | CUPS printers: driverless or driver setup, defaults, jobs; a panel button while printing and a notification when done |
| **fl-bluetooth** | BlueZ: pairing (with the panel's pairing agent), connecting, trust, battery levels; a panel button with quick connect |
| **fl-packages** | Software Packages: packages and updates through PackageKit, with application names and icons from AppStream: updates with changelogs, search, install/remove, a package's files, dependencies and reverse dependencies, sources, history; update notifications |
| **fl-flatpak** | Flatpak app store for Flathub and other sources, with a permissions editor; files, runtime and dependents of installed apps and runtimes; sources (Flatpak remotes) added, edited, disabled and removed, unused runtimes removed, repair |
| **fl-firewall** | firewalld: zones, services, ports, interfaces, sources, forwarding, panic mode |

Right-click menus are everywhere: every text field and text editor has Undo, Cut, Copy, Paste and
Select All, and the lists, tables and pictures of the programs have the commands that fit them.

![fldesktop](screenshots/desktop.png)

| | |
|---|---|
| ![launcher](screenshots/launcher.png) | ![files](screenshots/files.png) |
| ![editor](screenshots/editor.png) | ![terminal](screenshots/terminal.png) |
| ![calculator](screenshots/calculator.png) | ![greeter](screenshots/greeter.png) |
| ![settings](screenshots/settings.png) | ![keyboard](screenshots/keyboard.png) |
| ![mixer](screenshots/mixer.png) | ![charmap](screenshots/charmap.png) |
| ![notifications](screenshots/notifications.png) | ![file chooser](screenshots/filechooser.png) |
| ![printers](screenshots/printers.png) | ![bluetooth](screenshots/bluetooth.png) |
| ![packages](screenshots/packages.png) | ![flatpak](screenshots/flatpak.png) |
| ![firewall](screenshots/firewall.png) | ![task manager](screenshots/taskmgr.png) |
| ![video player](screenshots/video.png) | ![find files](screenshots/files-search.png) |
| ![performance](screenshots/taskmgr-performance.png) | ![widget styles](screenshots/styles.png) |
| ![lock screen](screenshots/lock.png) | ![accent colors](screenshots/appearance.png) |
| ![login screen settings](screenshots/login-screen.png) | ![proxy](screenshots/proxy.png) |
| ![file manager tabs and menu bar](screenshots/files-tabs.png) | ![connect to server](screenshots/files-connect.png) |
| ![system information: devices](screenshots/sysinfo-devices.png) | ![GTK menus in the accent color](screenshots/gtk-menus.png) |
| ![input settings: keyboard, shortcuts, mouse and touchpad, tablet](screenshots/settings-input.png) | ![displays and night light](screenshots/settings-displays.png) |
| ![Dillo (optional package)](screenshots/dillo.png) | ![NetSurf (optional package)](screenshots/netsurf.png) |
| ![AI chat: a character chat (optional package)](screenshots/ai-chat.png) | ![AI chat: a picture in the chat (optional package)](screenshots/ai-chat-picture.png) |
| ![YouTube viewer (optional package)](screenshots/youtube.png) |  |
| ![package files](screenshots/packages-files.png) | ![flatpak runtimes](screenshots/flatpak-runtimes.png) |

### GTK and Qt programs, Firefox, Chrome and LibreOffice

Settings > Appearance (and every login) passes the theme on to other
toolkits: GTK 3 and 4 get light or dark, the icon and cursor themes, the font,
fl-wm's title bar buttons (minimize, maximize, close) and, in `gtk.css`, the
desktop's colours: windows, lists and text fields, menus, tooltips, tabs, and
header bars in the colours of fl-wm's title bars, plus the accent (selections,
check boxes, switches, suggested buttons, links, and the item under the
pointer in menus, context menus and menu bars). Under Wayland GTK 3 takes the
theme, cursor, fonts and title bar buttons from GNOME's settings rather than
`settings.ini`, so in an fldesktop session they are written there too
(`org.gnome.desktop.interface`, with `gsettings`' dconf; a GNOME session on the
same account sees them until GNOME's own settings change them).
Qt programs get a qt5ct/qt6ct colour scheme whose highlight is the accent, or,
without qt5ct and qt6ct, Qt's GTK platform theme takes the same colours from
GTK 3. KDE's colour file `~/.config/kdeglobals` gets an "FLDesktop" colour
scheme with the accent for selections and the item under the pointer, unless
it names a scheme of your own.

The big programs that draw with GTK follow along:

- **Firefox**: with its default theme ("System theme — auto" in Add-ons and
  themes) its toolbars, tabs and menus take the header bar and window colours,
  the accent and light or dark. For this the GTK theme is fldesktop's own
  `fldesktop` / `fldesktop-dark`, GTK's Adwaita under another name: Firefox
  puts libadwaita's colours over any theme called Adwaita. Its own title bar buttons match fl-wm's; with
  "Title bar" ticked in Customize Toolbar it uses fl-wm's title bar instead.
- **Chrome and Chromium** (also Brave, Vivaldi and Edge): in their "GTK" mode
  (Settings > Appearance > Mode), with the window and header bar colours and
  the accent. They choose it by themselves only under GNOME and a few other
  desktops, so at login, while the browser is closed, the export sets it in
  the profiles that never chose a mode or installed a theme; a mode or theme
  you pick there stays. "Use system title bar and borders" gives them fl-wm's
  title bar.
- **LibreOffice**: `fl-session` sets `SAL_USE_VCLPLUGIN=gtk3` when its GTK 3
  backend is installed (Debian and Fedora: `libreoffice-gtk3`), so it draws
  with GTK 3 in the desktop's colours, with the accent and in dark mode. Set
  `SAL_USE_VCLPLUGIN` in `~/.config/fldesktop/environment` to choose another
  one (`qt6`, `kf6`).

Flatpak apps can't see `~/.config` from their sandbox, so the same export
adds read-only `xdg-config/gtk-3.0`, `xdg-config/gtk-4.0` and
`xdg-config/kdeglobals` grants and `QT_QPA_PLATFORMTHEME=kde` to the user's
global Flatpak overrides (`flatpak override --user --show`); the cursor, the
fonts, light or dark and the title bar buttons come to them from the desktop
portal (xdg-desktop-portal-fl's settings). Qt apps of the
KDE runtime then take their colours from `kdeglobals`, the way they do on
Plasma; runtimes without KDE's platform theme fall back to their own. A grant
you revoked there (`!xdg-config/…`) or a platform theme you set yourself is
left alone. `[Appearance] ToolkitColors=false` in `desktop.ini` leaves them
all alone.

### Icons, cursors and wallpapers

fldesktop brings its own icon theme (`fldesktop`, with the folders in eight
accent colors as `fldesktop-teal`, `-green`, `-orange`, `-red`, `-purple`,
`-pink` and `-graphite`, plus monochrome `fldesktop-mono` and
`fldesktop-mono-dark`, all with symbolic icons), two cursor themes
(`fldesktop-cursors`, `fldesktop-cursors-light`) and 15 wallpapers. When
"Folder icons follow the accent color" is on, picking an accent in Settings
switches to the matching icon theme.

![icons](screenshots/icons.png)

![wallpapers](screenshots/wallpapers.png)

They are generated: `tools/artwork/build.sh` (Python 3 and `rsvg-convert`)
writes the SVGs, renders the PNG sizes and packs the Xcursor files into
`data/icons` and `data/backgrounds`, which are committed. The SVGs only use
what FLTK's SVG renderer (nanosvg) draws: no masks, filters or clip paths, and
gradient coordinates in percent. `ctest -R artwork-check` checks the themes.

Screenshots are made in a headless session by `tools/screenshots.sh`.

All programs share `libfld` (XDG directories, desktop entries, icon themes,
mime types, trash, theme) and read their settings from `~/.config/fldesktop/`.

Screen readers: `libfld` has an AT-SPI2 bridge, so Orca and other assistive
technologies can read and work the fldesktop programs: windows, buttons,
check boxes, text fields, lists, sliders, tabs and menus, with their names,
states, text and values, focus events, and actions (click, set text, set a
value). It starts when the accessibility bus says assistive technologies are
on (Settings > Accessibility > Screen Reader turns this on) or with
`FLD_ATSPI=1`; `ctest -R atspi` tests it against the real AT-SPI registry.

## Building

Dependencies: CMake ≥ 3.19, a C11/C++17 compiler, FLTK ≥ 1.4 (built with
Wayland support), wlroots 0.18/0.19/0.20, wayland, wayland-protocols,
xkbcommon, libinput, pango/cairo, libdrm, pixman and libvterm. The system
tools also use glib, libpipewire 0.3 (fl-mixer, panel volume, Sound page),
polkit-agent-1 (fl-polkit-agent), libnm (fl-network, panel network, Network
page), fontconfig (fl-charmap), libcups (fl-printers, panel printer button),
packagekit-glib2 (fl-packages), libflatpak and appstream ≥ 1.0 (fl-flatpak),
GStreamer with its base plugins (fl-media-player, fl-webcam), libarchive (fl-archive), PAM (fl-lock),
WPE WebKit (fl-web: with the WPE Platform API, or libwpe and WPEBackend-fdo);
poppler-cpp, and libxml2, libarchive and Pango for e-books, OpenDocument text, Markdown and comic books (fl-docs);
UPower, power-profiles-daemon and UDisks2 are used at run time when present;
gio is used for notifications, the portal, Bluetooth and the firewall. Without
one of them the parts that need it are left out.

```sh
# Arch Linux
sudo pacman -S cmake ninja fltk wlroots0.20 libvterm wayland-protocols pango librsvg libinput \
  glib2 libpipewire polkit libnm fontconfig libcups packagekit flatpak appstream libjxl gstreamer gst-plugins-base libarchive \
  wpewebkit
# Debian 13 (trixie)
sudo apt install cmake ninja-build pkgconf libfltk1.4-dev libwlroots-0.18-dev libvterm-dev \
  wayland-protocols libwayland-dev libxkbcommon-dev libinput-dev libpango1.0-dev librsvg2-dev libdrm-dev \
  libglib2.0-dev libpipewire-0.3-dev libpolkit-agent-1-dev libnm-dev libssl-dev libfontconfig-dev \
  libcups2-dev libpackagekit-glib2-dev libflatpak-dev libappstream-dev libjxl-dev libarchive-dev libgstreamer1.0-dev \
  libgstreamer-plugins-base1.0-dev libegl-dev libgles-dev libgl-dev \
  libpam0g-dev libwpewebkit-2.0-dev libwpe-1.0-dev libwpebackend-fdo-1.0-dev

cmake -B build -G Ninja
cmake --build build
ctest --test-dir build          # unit tests + a headless compositor smoke test
sudo cmake --install build
```

Each component can be switched off, e.g. `-DFLD_BUILD_WM=OFF` to build only
the FLTK applications for use under another compositor.

### Packages

* **Arch:** `cd packaging/arch && makepkg -si` builds split packages
  (`fldesktop`, `fldesktop-wm`, `fldesktop-shell`, `fldesktop-greeter`,
  `fldesktop-term`, `fldesktop-settings`, `fldesktop-lock`, `fldesktop-icon-theme`,
  `fldesktop-mixer`, …) from the checkout.
* **Debian/Ubuntu:** `cp -r packaging/debian debian && dpkg-buildpackage -b -us -uc`
  produces the same set of `.deb` packages.
* **Optional browsers:** `fldesktop-dillo` and `fldesktop-netsurf` are built
  from upstream sources (`extras/`, listed in `extras/sources.txt`) by their
  own PKGBUILD (`packaging/extras/arch`) and source package
  (`packaging/extras/debian`; run `tools/fetch-extras.sh` first). The desktop
  only suggests them. In a build tree: `tools/fetch-extras.sh && cmake -B build
  -DFLD_BUILD_DILLO=ON -DFLD_BUILD_NETSURF=ON`.
* **Boot splash:** `fldesktop-plymouth-theme` installs a Plymouth theme
  (`data/plymouth/fldesktop`). The Debian package selects it, adds
  `quiet splash` to GRUB's kernel command line and rebuilds the initramfs (and
  undoes this when removed). Elsewhere enable it with
  `sudo plymouth-set-default-theme -R fldesktop` (with `splash` on the kernel
  command line). The live image selects it, and systems installed from it
  keep it.
* **Checking the boot in a VM:** `tools/qemu-run.sh` starts a disk image in
  QEMU inside a container and `tools/qemu-ctl.py` takes screenshots (also a
  series of them through the boot), types and runs commands in the guest
  (see the comments at the top of both).

CI (`.github/workflows/ci.yml`) builds and tests on Arch (wlroots 0.20) and
Debian trixie (wlroots 0.18). `.github/workflows/repo.yml` builds the packages
(Debian amd64 + arm64, Arch x86_64) and publishes them to the package
repositories below: every push to `main` goes to the *devel* channel, every
`v*` tag to the *stable* channel and to the GitHub release.

The tag sets the version; nothing in the tree needs editing before a release:

```sh
git tag v0.2.0 && git push origin v0.2.0     # release 0.2.0
git tag v0.2.0-2 && git push origin v0.2.0-2 # rebuild of 0.2.0 (Debian 0.2.0+r2, Arch pkgrel=2)
```

Versions are any dotted numbers (`v1.0`, `v0.2.0`, `v1.2.3.4`). Builds of `main`
are `<latest release>+git<count>.g<hash>`. `packaging/version.sh` works the
versions out; run it to see what a build of the checkout would be called.

### Package repositories

Signed apt and pacman repositories are at <https://yjlion.github.io/fldesktop/>
(key fingerprint `4A49 3D03 7B26 F761 9470  F830 60F9 733B 07BD AA7B`).

```sh
# Debian 13 (trixie); use the suite trixie-devel for builds of main
sudo curl -fsSLo /usr/share/keyrings/fldesktop-archive-keyring.asc \
  https://yjlion.github.io/fldesktop/fldesktop-archive-keyring.asc
echo "deb [signed-by=/usr/share/keyrings/fldesktop-archive-keyring.asc] https://yjlion.github.io/fldesktop/debian trixie main" \
  | sudo tee /etc/apt/sources.list.d/fldesktop.list
sudo apt update && sudo apt install fldesktop fldesktop-greeter fldesktop-archive-keyring
```

```sh
# Arch Linux
curl -fsSLO https://yjlion.github.io/fldesktop/fldesktop-archive-keyring.asc
sudo pacman-key --add fldesktop-archive-keyring.asc
sudo pacman-key --lsign-key 4A493D037B26F7619470F83060F9733B07BDAA7B
# add to /etc/pacman.conf (arch/devel/$arch for builds of main):
#   [fldesktop]
#   Server = https://yjlion.github.io/fldesktop/arch/stable/$arch
sudo pacman -Syu fldesktop fldesktop-greeter fldesktop-keyring
```

The repository tree lives on the `gh-pages` branch; `packaging/repo/publish.sh`
adds packages to it (needs the `FLD_REPO_GPG_KEY` secret in CI).

## Running

* From a display manager: choose the **fldesktop** session (installed to
  `/usr/share/wayland-sessions`).
* From a text console: run `fl-session`.
* Nested inside another Wayland session for testing: run `fl-wm`.
* With greetd: on Debian, installing `fldesktop-greeter` sets it up: fl-greet
  replaces greetd's default text login (`agreety`), and greetd becomes the
  display manager when you choose it (asked when another one is installed;
  `sudo dpkg-reconfigure fldesktop-greeter` to change it). It starts at the
  next boot. On other systems, replace agreety with fl-greet and restart greetd:

  ```sh
  sudo cp /etc/greetd/config.toml /etc/greetd/config.toml.orig
  sudo cp /usr/share/fldesktop/config.toml /etc/greetd/config.toml
  sudo systemctl enable greetd && sudo systemctl restart greetd
  # OpenRC (Alpine, Devuan with OpenRC): sudo rc-update add greetd default && sudo rc-service greetd restart
  # sysvinit (Devuan): sudo update-rc.d greetd defaults && sudo service greetd restart
  ```

  Without systemd, install elogind (it gives the session its seat, its
  `XDG_RUNTIME_DIR` and the logind API that power actions and lock-on-suspend
  use); fl-autostart starts PipeWire when nothing else does.

  The shipped file has the right greeter user and VT for the distribution
  (Arch: `greeter`, VT 1; Debian: `_greetd`, VT 7); elsewhere set
  `command = "fl-greet-session"` (it runs `cage -s -d -- fl-greet` with the
  cursor theme of `greeter.ini`) and keep the `user` greetd came with.
  `fl-greet --demo` shows the greeter without greetd. **Settings > Login
  Screen** sets its background, style, accent color, icons, cursor, the users
  it lists and its on-screen keyboard (`Keyboard=button|always|never`) in
  `/etc/fldesktop/greeter.ini`, asking for an administrator password.

  Saved passwords live in GNOME Keyring. Debian's greetd unlocks it with the
  login password once `libpam-gnome-keyring` is installed (the metapackage
  recommends it). On Arch, add to `/etc/pam.d/greetd`:
  `auth optional pam_gnome_keyring.so` after the auth lines and
  `session optional pam_gnome_keyring.so auto_start` after the session lines.

Running uninstalled from the build tree (nested in your current session):

```sh
tools/run-dev.sh            # whole desktop
tools/run-dev.sh -s fl-term # only a terminal
```

### Default shortcuts

| Keys | Action |
|------|--------|
| Super+Space | Application launcher |
| Super+Enter / Super+T | Terminal |
| Super+E | File manager |
| Super+D | Show desktop |
| Super+Q, Alt+F4 | Close window |
| Super+Left / Right / Up / Down | Snap to halves and quarters; Up maximizes a free window, Down restores and minimizes |
| Super+R | Resize with the arrow keys (Shift: finer), Enter keeps, Escape undoes |
| Super+= / Super+- / Super+0 | Zoom the screen in and out around the pointer, end the zoom |
| Super+F | Fullscreen (F11 is left to the applications) |
| Alt+Tab, Alt+Shift+Tab | Window switcher: hold Alt, Tab / arrows to choose, release to switch, Esc to cancel |
| Super/Alt+drag, Super/Alt+right-drag | Move / resize any window |
| Super+L | Lock the screen |
| Print, Shift+Print | Screenshot of the whole screen / of a rectangle: saved and copied (fl-snip, needs grim) |
| Super+Shift+S | Snip a part of the screen and mark it up |
| Super+Shift+R | Reload configuration |
| Ctrl+Alt+Backspace | Quit the session |

Bindings, keyboard layout, pointer settings, outputs and autostart programs
are configured in `~/.config/fldesktop/wm.ini`; an annotated example is
installed as `/usr/share/fldesktop/wm.ini.example`.

## Settings

`fl-settings` (or `fl-settings PAGE`, see `fl-settings --list`) edits the
files below. Changes apply at once where possible: fl-wm reloads `wm.ini`, and
fl-panel and fl-desktop restart themselves when their settings or the theme
change. Other applications use a new theme at their next start. The Displays
page uses the wlr-output-management protocol (so `wlr-randr` and `kanshi` work
too) and reverts a change after 15 seconds unless you keep it. Language &
Region writes `~/.config/fldesktop/environment`, read by `fl-session` at login.
**Proxy** keeps the proxy variables the session started with (`http_proxy`
and friends, e.g. from `/etc/environment`) or replaces them: no proxy, or
manual HTTP/HTTPS/FTP/SOCKS proxies with a list of hosts to reach directly.
The change goes to the `[environment]` section of `wm.ini`, so every program
started from then on, by fl-wm or by the panel, launcher and file manager,
gets it; D-Bus activated services get it too. **Screen Lock** sets the idle
timeout, locking before suspend and what the lock screen shows. **Input** has
Keyboard, Shortcuts, Mouse & Touchpad and Tablet & Pen as tabs, and Night
Light is a tab of **Displays**; their old ids (`fl-settings keyboard`,
`fl-settings nightlight`, ...) open the tab.

**Users > Parental Controls…** uses malcontent when it is installed (it is
optional, like Orca; without it the button is greyed out). For a standard
account it sets which apps may start, whether
Flatpak apps may be installed for the account or for everyone, an age rating
for apps, and the hours the account may log in (enforced by
`pam_malcontent`). Settings are stored by AccountsService, and saving them asks
for an administrator. Flatpak enforces the app list itself. fldesktop leaves
blocked apps out of its menus, launcher and "Open with" lists, refuses to
start them, and hides apps the account may not run, or that are rated too
old for it, in `fl-flatpak`. Without malcontent nothing is filtered.

Programs whose desktop entry has `Categories=Settings` (or
`X-FLDesktop-Settings=true`) appear under **More**. A new built-in page is one
C++ file in `apps/fl-settings/pages/` plus one `fld_settings_page()` line in
`apps/fl-settings/CMakeLists.txt`.

The session also starts `fl-polkit-agent` (from `/etc/xdg/autostart`) for
administrator password prompts, `fl-notifyd` for notifications and
`fl-packages --check-updates` to announce updates; fl-panel answers
NetworkManager's Wi-Fi password requests and is the Bluetooth pairing agent.
`fl-autostart` passes `WAYLAND_DISPLAY` to D-Bus activated programs, so
`xdg-desktop-portal-fl` (chosen by `fldesktop-portals.conf`) can show its
dialogs.

## Configuration files

| File | Used by |
|------|---------|
| `~/.config/fldesktop/wm.ini` | compositor: appearance, keys, input, outputs, autostart, `[lock] idle_minutes`, `[environment]` variables for new programs |
| `~/.config/fldesktop/desktop.ini` | `[Appearance]` theme (light/dark), accent, fonts, `Contrast=high`, `TextScale=1.25`; `[Desktop]` wallpaper; `[General]` icon theme, terminal; `[Lock]` lock screen; `[NightLight]` night light; `[Proxy]` proxy settings |
| `~/.config/fldesktop/panel.ini` | `[Panel] QuickLaunch=`, `KeyboardButton=auto\|always\|never`; `[Clock] Format=` |
| `~/.config/fldesktop/environment` | `LANG`, `LC_*` and other variables for the session; in a virtual machine `fl-session` sets `WLR_NO_HARDWARE_CURSORS=1` unless this file sets it (`=0` keeps the hardware cursor) |
| `~/.config/fldesktop/osk.ini` | `[Keyboard] Layout=us\|de\|fr`, `Height`, `MaxWidth`, `KeyPreview=true\|false` |
| `~/.config/fldesktop/charmap.ini` | font, size, recently used characters |
| `~/.config/fldesktop/term.ini` | `[Terminal] ColorScheme=dark\|light`, `FontSize`, `Scrollback`, `Opacity=0.2..1`, `ShowMenuBar`, `ShowTabs=auto\|always\|never` (Edit > Preferences) |
| `~/.config/fldesktop/webcam.ini` | `[Webcam] Camera`, `Resolution`, `Mode=photo\|video`, `Mirror`, `RecordSound`, `Timer=0\|3\|10`, `PhotoFormat=jpg\|png` |
| `~/.config/fldesktop/notifications.ini` | `[Notifications] DoNotDisturb`, `Timeout`, `HistorySize`, `Muted` |
| `~/.config/fldesktop/updates.ini` | `[Updates] Check=hourly\|daily\|weekly\|never`, `Notify` |
| `/etc/fldesktop/greeter.ini` | `[Greeter] Background`, `MinUid`, `HideUsers`, `RememberUser`, `Clock24`, `ShowPowerButtons`, `Keyboard=button\|always\|never`, `KeyboardLayout`; `[Appearance] Theme`, `Accent`, `FontSize`; `[General] IconTheme`; `[Cursor] Theme`, `Size` |

## How the shell works

FLTK cannot create layer-shell surfaces by itself. libfld's `fld-layer`
library (`fld/layer_shell.h`) adds that: it intercepts the requests by which
FLTK makes a borderless window an xdg_toplevel and makes it a
`zwlr_layer_surface_v1` instead, with FLTK's menus and tooltips as its
popups. fl-panel and fl-desktop use it, as the namespaces `fldesktop.panel`
and `fldesktop.desktop`, so they also run under other wlroots compositors;
`FLD_NO_LAYER_SHELL=1` turns it off.

The other shell windows (launcher, OSD, on-screen keyboard, panel popups,
notifications), and the panel and desktop when layer-shell is off, are
ordinary borderless toplevels. fl-wm recognises them by their app id/title
(`fldesktop.panel`, `fldesktop.desktop`, `fldesktop.launcher`, `fldesktop.osk`,
`fldesktop.panel-popup`, `fldesktop.notification`) **and** checks
that the client executable is the matching program installed next to `fl-wm`,
then pins them to the right layer and position and reserves the panel's space.
The same executable check applies to the two layer namespaces.
The lock screen (`fldesktop.lock`) must moreover be the very `fl-lock`
process fl-wm started; the session unlocks only when that process exits with
status 0.
The taskbar uses the standard wlr-foreign-toplevel-management protocol, and
third-party layer-shell clients (bars, notification daemons, wallpaper tools)
work as well.

## License

GPL-2.0-or-later, see [COPYING](COPYING). The wlr protocol XML files in
`protocols/` keep their own MIT-style licenses; `data/charmap/Blocks.txt` is
under the Unicode License v3 ([LICENSE.unicode](data/charmap/LICENSE.unicode)).
