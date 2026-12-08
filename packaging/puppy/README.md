# FLpup: a Puppy Linux with fldesktop

FLpup64 is a [Puppy Linux](https://puppylinux-woof-ce.github.io/) built with
[woof-CE](https://github.com/puppylinux-woof-CE/woof-CE). It starts from
woof-CE's own Wayland Puppy (`woof-distro/x86_64/debian/dpupt64wayland`,
Debian trixie) and swaps:

| dpupt64wayland | FLpup64 |
|----------------|---------|
| labwc, sfwbar, the labwc menu and tweaks (TrixiePup's support files, `zz_trixiepup64_labwc`, stay) | fldesktop (fl-wm, the panel, launcher and desktop) and its apps, from the [fldesktop apt repository](https://yjlion.github.io/fldesktop/) |
| connman, connman-gtk | NetworkManager (fl-network, the panel's network menu) |
| `startlabwc` (run by `/root/.profile` on tty1) | `startfldesktop` (`rootfs/usr/bin/startfldesktop`) |
| PupControl's Settings icon: `wl-control-panel.sh` | `fl-settings` |

Everything else is Puppy's: the init, the save file and `PUPMODE`, PPM, the
first-shutdown dialogs, Firefox, the Puppy tools.

`make-flpup.sh` writes `woof-distro/x86_64/debian/flpup64` from
`dpupt64wayland` each time, so FLpup follows woof-CE's changes instead of
keeping a copy of its 400-line package list.

## Build

With GitHub Actions: run the **Puppy Linux (FLpup)** workflow
(`.github/workflows/puppy.yml`) by hand. It takes the fldesktop packages
(stable or devel) and a woof-CE branch, and keeps the ISO and the SFS files
as a build artifact for 14 days. A build takes two to three hours.

By hand, on a Debian or Ubuntu machine (as woof-CE's
[README](https://github.com/puppylinux-woof-CE/woof-CE#readme) explains):

```sh
git clone https://github.com/puppylinux-woof-CE/woof-CE.git
fldesktop/packaging/puppy/make-flpup.sh woof-CE stable   # or devel
cd woof-CE
sudo ./merge2out woof-distro/x86_64/debian/flpup64
cd ../woof-out_*
sudo ./0setup && sudo ./1download && sudo ./2createpackages && sudo ./3builddistro
```

## How fldesktop runs on Puppy

- **As root, like every Puppy.** Administrator actions (Settings > Users, Date
  & Time, Sharing, Disks) run their helpers directly; there is no polkit and
  no password prompt. Programs that refuse root (Firefox, the mail and
  torrent programs) run as `spot` through Puppy's `run-as-spot`.
- **Users.** Settings > Users lists `spot` (uid 502): FLpup sets `UID_MIN 500`
  in `/etc/login.defs`. Puppy has no `wheel` or `sudo` group, so there is no
  account type to choose.
- **No login screen.** Puppy logs root in on tty1 itself; Settings > Login
  Screen says greetd is not set up.
- **Sound.** PipeWire runs as `spot` (as in every Puppy); `startfldesktop`
  points root's programs at it (`PIPEWIRE_RUNTIME_DIR`, `PULSE_SERVER`).
- **Shut Down and Restart** run Puppy's `poweroff` and `reboot`, which ask
  about the save file on the first shutdown, then end fl-wm
  (`/etc/windowmanager`) and power off. Log Out goes back to the console;
  `startfldesktop` starts the desktop again.
- **Left out:** the greeter, the polkit agent, Services (Puppy's init has no
  service manager fl-services can drive), Packages and Flatpak (Puppy has
  PPM), Firewall (Puppy has its own), and fl-web (Firefox is there).

## Not tested yet

FLpup has not been booted yet. Things to check on the first ISO:

- NetworkManager starting at boot from `/etc/init.d` without systemd, and
  Puppy's own network wizard not fighting it.
- Puppy's `/etc/xdg/autostart` entries under fl-autostart (some are written
  for labwc or X).
- Mounting from the panel and fl-files through UDisks2 without polkit.
