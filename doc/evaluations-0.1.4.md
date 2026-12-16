# Evaluations for 0.1.4

## Memory use

### How it was measured

`tools/memstat.sh` sums PSS (each process's fair share of shared pages), RSS
and private memory for every running `fl-*` process from
`/proc/<pid>/smaps_rollup`.

The session was headless `fl-wm` (pixman renderer, one 1280×720 output)
running `fl-desktop`, `fl-panel`, `fl-notifyd` and `fl-cliphist`, with six
files on the desktop and a 3840×2160 PNG as the wallpaper. All binaries were
RelWithDebInfo builds from the build tree.

### Findings

| Process | PSS before | PSS after |
|---|---:|---:|
| fl-wm | 12.9 MB | 12.8 MB |
| fl-desktop | **52.0 MB** | **27.8 MB** |
| fl-panel | 21.8 MB | 22.0 MB |
| fl-notifyd | 12.2 MB | 12.2 MB |
| fl-cliphist | 2.4 MB | 2.4 MB |
| **Total** | **102.3 MB** | **77.2 MB** |

**The wallpaper was the one large, avoidable cost.** `fl-desktop` kept the
decoded file (about 33 MB for a 4K photo) as well as the copy scaled to the
screen. It now keeps only the scaled copy, and decodes the file again when
the screen size or the wallpaper changes. With the default SVG wallpaper this
makes no difference: the SVG source was never drawn at full size.

These were measured and not changed, because the gain is too small for the
risk:

- **A shared libfld.** libfld and the `common/*` helpers are linked
  statically into every program, which is why the files look large:
  `fl-panel` is 21 MB and `fl-settings` 29 MB. That is mostly debug info,
  which is never loaded. The code itself is small: all of libfld is 780 KB of
  text, each program links only the parts it uses, and the resident code of
  each program is 0.1–1.1 MB (2.3 MB for the whole session, libfld included).
  A shared library would save well under 1 MB per session. It would also cost
  relocation pages in every process, a library package and an ABI to keep.
- **gio only when a screen reader is on.** Every FLTK program loads
  glib/gio, for the AT-SPI bridge and the D-Bus clients. That costs 72 KB of
  private pages per process, plus a 110–330 KB share of the library pages.
  Loading the bridge with `dlopen` would save less than 0.3 MB per program,
  and fl-wm loads glib anyway, through Pango.
- **`malloc_trim` after loading the wallpaper.** No change: the 8 MB heap
  left in `fl-desktop` is data still in use (icons, fonts, the window's
  buffers).
- **`MALLOC_ARENA_MAX=2`.** 0.2 MB in total.
- **Smaller icon caches.** `fld::icon()` and `fld::symbolic_icon()` promise
  never to free an image, and widgets keep those pointers (the desktop's
  items, the panel's buttons). An LRU cache would have to change that
  promise in every caller. Programs already restart when the icon theme
  changes, so images from an old theme do not pile up.

### What remains

- `fl-desktop` peaks at about 62 MB while it decodes a 4K photo. Decoding
  JPEGs at a reduced scale (libjpeg can do this) would lower that peak, but
  FLTK's `Fl_JPEG_Image` does not offer it.
- `fl-panel` (22 MB) and `fl-notifyd` (12 MB) are FLTK plus fontconfig and
  cairo for each process. Making them smaller means doing without those, or
  merging processes, for example running notifications inside the panel. That
  is a design decision, not a quick win.

  *Update, December 2026:* fl-panel now serves notifications itself and
  fl-notifyd runs only when no panel does. Measured the same way (headless
  fl-wm, pixman), fl-notifyd on its own used 11.8 MB PSS after showing one
  popup. With the panel serving, that process is gone, and the panel grew by
  0.2 MB once it had shown a popup (20.5 MB in that run). The saving is
  about 11.5 MB per session.

## A Debian live image

### The choice: live-build

- **live-build** is what Debian uses for its own live images. It works from
  a plain directory of package lists, hooks and files, in a `debian:trixie`
  container on a GitHub runner, with its chroots in a privileged container.
  Its output is a hybrid ISO that boots on BIOS and UEFI, from USB or DVD.
- **mkosi** is newer and builds without root. But it targets disk images and
  systemd-boot more than live media, and it is not what Debian's own live
  images are made with.

### What is in the repository

- `packaging/live/build.sh [stable|devel] [outdir]` runs `lb config` and
  `lb build`. It adds the fldesktop apt repository (trixie or trixie-devel)
  with the key from `packaging/repo/fldesktop-archive-keyring.asc`.
- `packaging/live/config` holds:
  - the package list: fldesktop, the greeter, Plymouth, NetworkManager,
    PipeWire;
  - the greetd config: the live user `user` (password `live`) is logged in
    directly, and fl-greet shows after logging out;
  - a hook that sets the fldesktop Plymouth theme and enables greetd.
- The **Live image** workflow (`.github/workflows/live.yml`) is started by
  hand. It builds the amd64 ISO and keeps it as a build artifact for 14 days.
  It does not publish to Pages, because the files are large.

### Installer and size (later)

- **Calamares** installs the live system (`fldesktop-install`, the
  "Install fldesktop" icon on the live desktop, and a button in Welcome).
  The settings are in `config/includes.chroot/etc/calamares`. It copies the
  squashfs, removes the live packages and the installer, turns off the
  automatic login, and puts in `grub-efi-amd64` or `grub-pc` from copies kept
  in the image. The first user is in the `sudo` group.
- **Size.** The ISO went from 1,479 MB to 1,224 MB, with Calamares and Qt 6
  added:
  - a list of laptop firmware instead of all of non-free-firmware (netronome,
    marvell-prestera and similar were 300 MB unpacked)
  - xz squashfs with 1 MiB blocks and the x86 filter
  - no apt indexes, memtest or zsync
  - three large Recommends pinned out (`config/archives/live-size.pref.chroot`)

  Docs and man pages are kept.
- **Checked in QEMU** (UEFI, OVMF): the live desktop boots, Calamares erases a
  20 GB disk and installs, and the installed system starts at fl-greet. The
  user is in `sudo`, the Firewall works without a password, and the live and
  installer packages are gone.
- **The boot, the login and the lock screen, checked in QEMU** (screenshots
  every half second with `tools/qemu-run.sh` and `tools/qemu-ctl.py`), and
  what changed:
  - The installed system's initrd was 135 MB, 160 MB of it unpacked the
    firmware of every graphics driver (Plymouth's hook copies all of them).
    The installer now adds a hook that keeps only the drivers of the
    computer's own graphics cards: 63 MB, and GRUB loads it in about a
    second instead of three. Disks, USB and network keep all their drivers.
  - GRUB's menu is hidden (2 seconds, Esc shows it) unless os-prober finds
    another system.
  - From power on to the login screen (QEMU, std VGA): 28.5 seconds before,
    24.5 now; the splash shows 5 seconds sooner.
  - The splash's password field (encrypted disks) showed no bullets: the
    script made them in a variable local to its callback.
  - The login screen: the card kept an empty strip for messages, the
    password field turned into a dark block when it redrew part of its
    text, and the buttons on the wallpaper were plain grey FLTK buttons.
    The lock screen now has the same card, fields and buttons.
  - The desktop had a light line along the top and left edges (FLTK copies
    an offscreen half a pixel off), and Escape on the desktop closed it for
    good, leaving a black screen behind the panel.
  - Under greetd the session's messages went to the VT under fl-wm; now to
    the journal (`journalctl -t fldesktop`).

### Not done yet

- **arm64 images.**
- **A BIOS (legacy boot) install** has not been tried; only UEFI has.
- **Secure Boot**: the installed system uses unsigned GRUB (no shim).
- **Building from the packages of the same CI run.** `build.sh` already
  takes `.deb` files placed in `config/packages.chroot/`.
- **The live image's initrd is 136 MB**: it has to start on any graphics
  card, so it keeps all their drivers and firmware.
- **A black second between the splash and the login screen**, while cage
  starts. Plymouth's `quit --retain-splash` would cover it, but it left greetd
  waiting for its VT at boot.
- **QEMU's virtio-vga without 3D** shows parts of older frames (the lock
  screen seemed late, the login screen sometimes stayed black until a VT
  switch). The guest draws them right: `-vga std` and real hardware show
  them.

## libproxy

Not evaluated (dropped from 0.1.4).
