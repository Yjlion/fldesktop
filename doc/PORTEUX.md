# A PorteuX version of fldesktop: feasibility

[PorteuX](https://github.com/porteux/porteux) is a small live and portable
distribution built on Slackware64-current, with sysvinit and a module system
(`.xzm` squashfs images that are stacked at boot). It offers eight desktops
(Cinnamon, COSMIC, GNOME, KDE, LXDE, LXQt, MATE, Xfce), each as one module.
This note is about adding fldesktop as a ninth module. Nothing in it is built
yet.

Checked on 2026-12-13 against PorteuX `main` and Slackware64-current's
`PACKAGES.TXT` of the same day.

**Verdict: feasible, about the size of the Alpine port, with no blocker.**
Slackware-current already ships almost everything fldesktop links to,
including wlroots 0.20, elogind and seatd. Four packages need SlackBuilds
(FLTK 1.4, libvterm, greetd, cage), one app needs a third init backend, and
everything else is a matter of packaging.

## How PorteuX is built

* Build order: `000-kernel`, `001-core`, `002-gui`, `002-xtra`,
  `003-<desktop>`, then optional `05-devel`, `08-multilanguage` and others.
  Each folder has a `create-module.sh`, run as root, that writes an `.xzm` to
  `/tmp/porteux-builder-<version>`.
* A desktop folder (`003-lxqt` is a good model) has `create-module.sh`,
  `download-packages.sh` (Slackware packages to fetch), `deps/`, `extras/`,
  `packages/`, and a folder named after the desktop with one SlackBuild per
  package. Shared SlackBuilds are in `common/`.
* `builder-utils/helper.sh` holds the common steps: `make_module`
  (`mksquashfs -comp zstd`), `finalize` (writes `etc/porteux/<module>.ver`),
  `strip_package`.
* The repository builds modules, not ISOs. The ISO tree is under `iso/`, and
  a module is added by putting it in `porteux/modules`, or in
  `porteux/optional` to load on demand (`activate <module>.xzm`).
* `001-core` ships sysvinit with the BSD-style `/etc/rc.d`, PAM, polkit and
  NetworkManager. `002-gui` adds PipeWire and WirePlumber, xdg-desktop-portal,
  flatpak, libjxl, appstream and labwc (a wlroots compositor).
* `003-cosmic` already builds greetd (from a SlackBuild in
  `003-cosmic/deps/greetd`) and starts COSMIC through it. fldesktop can reuse
  that SlackBuild.

## Dependencies

| fldesktop needs | Slackware64-current | Notes |
|---|---|---|
| wlroots 0.18–0.20 | wlroots 0.20.2 | fl-wm builds against 0.20 (CI covers it on Arch) |
| FLTK 1.4 | **missing** | SlackBuild needed; must be built with Wayland, Cairo and Pango, as on Debian |
| libvterm | **missing** | SlackBuild needed (fl-term); small, plain make |
| greetd | **missing** | reuse PorteuX's `003-cosmic/deps/greetd` |
| cage | **missing** | SlackBuild needed (meson, against the shipped wlroots) |
| elogind | 257.16 | provides the logind API fl-lock, the portal and power actions use |
| seatd | 0.9.3 | alternative seat backend for wlroots |
| PAM | pam 1.7.4, `/etc/pam.d/system-auth` | fl-lock's CMake picks `system-auth` by itself |
| libinput, libxkbcommon, libdrm, pixman, wayland-protocols | yes | |
| Xwayland | xorg-server-xwayland 24.1.15 | |
| pango, cairo, librsvg, libjxl, poppler, enchant, avahi, xcb-util-wm | yes | |
| PipeWire, WirePlumber | 1.6.12, 0.5.21 | |
| NetworkManager (libnm), BlueZ, CUPS, UPower, UDisks2, polkit | yes | |
| GStreamer | 1.28.10 | media player, webcam, recorder |
| xdg-desktop-portal | 1.22.1 | |
| flatpak, appstream | flatpak: built by PorteuX `002-gui` | fl-flatpak can link to it |
| PackageKit | **missing** | build with `-DFLD_BUILD_PACKAGES=OFF`; Slackware's packages are not PackageKit's |
| firewalld | not in Slackware | build with `-DFLD_BUILD_FIREWALL=OFF` |
| WPE WebKit (fl-web) | not in Slackware | `-DFLD_BUILD_WEB=OFF`, as on Alpine |

## What changes in fldesktop

1. **fl-services:** it knows systemd and OpenRC (`apps/fl-services/services_util.h`,
   `enum class Init`). On Slackware it reports that services cannot be managed.
   A third backend for `/etc/rc.d` would treat a script's executable bit as
   "enabled" and run `/etc/rc.d/rc.<name> start|stop|status` through pkexec.
   Until then, leave the app out of the module (`-DFLD_BUILD_SERVICES=OFF`).
2. **Session start:** fl-session already runs without systemd: it logs to
   `~/.local/state/fldesktop/session.log` when `systemd-cat` is missing, and
   fl-autostart starts PipeWire when nothing else does. `rc.elogind` must be
   running (check that PorteuX's `001-core` enables it, as Slackware does by
   default).
3. **Login screen:** greetd + cage + fl-greet, as on Debian. greetd starts
   from `/etc/inittab` (or `rc.4`, Slackware's runlevel-4 script for display
   managers), and its config is the same `config.toml`. The fallback is to
   ship only the `wayland-sessions/fldesktop.desktop` entry and use whatever
   display manager PorteuX starts.
4. **Power and lock:** these use logind (elogind here), so they work as on
   Alpine. Firewall, Packages and Services are the apps to leave out or adapt.
5. **Boot splash:** PorteuX boots with syslinux/GRUB and its own initrd, not
   Plymouth, so the Plymouth theme does not apply. A matching boot
   background picture is enough.

## Recommended route

1. Add `packaging/porteux/` with `003-fldesktop/create-module.sh` and
   `download-packages.sh` in PorteuX's layout, and SlackBuilds for FLTK 1.4,
   libvterm, cage and fldesktop. Take greetd's from `003-cosmic`.
2. Configure fldesktop like the Alpine package (`packaging/alpine/APKBUILD`):
   `-DFLD_BUILD_WEB=OFF -DFLD_BUILD_PACKAGES=OFF -DFLD_BUILD_FIREWALL=OFF
   -DFLD_BUILD_SERVICES=OFF -DFLD_INSTALL_PLYMOUTH=OFF`, with
   the PAM stack left to auto-detect `system-auth`.
3. Build in a Slackware64-current container (for example `aclemons/slackware:current`)
   with PorteuX's `001-core` and `002-gui` modules unpacked as the root, then
   boot a PorteuX ISO with the module added, in QEMU (`tools/qemu-run.sh`).
4. First release: the desktop session from PorteuX's existing display manager.
   Second step: greetd + fl-greet as the login screen, and the rc.d backend
   for fl-services.
5. Offer the module to PorteuX upstream as `003-fldesktop` once it boots.

Rough size: two to three working sessions for steps 1–3, mostly SlackBuilds
and boot testing; the fl-services backend is a few hundred lines.

## Not checked yet

* Whether PorteuX's `001-core` starts elogind by default.
* Which display manager PorteuX starts for the desktops other than COSMIC.
* Whether Slackware's FLTK SlackBuild (on SlackBuilds.org) has reached 1.4.
