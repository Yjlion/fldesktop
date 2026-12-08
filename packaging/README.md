# Packaging

| Directory | Distribution | How it is built | Tested in CI |
|-----------|--------------|-----------------|--------------|
| `arch/` | Arch Linux (split packages) | `makepkg` from the checkout | yes (packages.yml) |
| `debian/` | Debian trixie and later | `dpkg-buildpackage` | yes (packages.yml) |
| `extras/arch/`, `extras/debian/` | the optional browsers `fldesktop-dillo` and `fldesktop-netsurf` (Arch, Debian) | `makepkg`; `tools/fetch-extras.sh`, then `dpkg-buildpackage` with `extras/debian` as `debian/` | yes (packages.yml) |
| `fedora/fldesktop.spec` | Fedora (one package) | `rpmbuild -bb` with `_sourcedir` = the checkout | no |
| `alpine/APKBUILD` | Alpine Linux (OpenRC) | `abuild -r` in `packaging/alpine` | no |
| `../flake.nix` | Nix / NixOS | `nix build` | no |
| `live/` | a live image (Debian based) | `live/build.sh` | on release |
| `puppy/` | FLpup64, a Puppy Linux (woof-CE, Debian trixie based) | `puppy/make-flpup.sh` into a woof-CE checkout, then woof-CE's build | by hand (puppy.yml) |

The Fedora, Alpine and Nix files follow the Debian and Arch package lists but have not
been built by the project yet; reports and fixes are welcome. All need FLTK 1.4 and
wlroots 0.18 – 0.20.

The optional browsers are built from upstream sources (Dillo 3.3, netsurf-all 3.11,
pinned in `../extras/sources.txt`) in packages of their own, so the desktop's
build needs none of their dependencies. The desktop only suggests them
(Debian `Suggests`, Arch `optdepends`); the live image leaves them out. Fedora,
Alpine and Nix do not package them.

`version.sh` derives the version from the git release tags (`v*`); packages pass it in
with `-DFLD_VERSION=...`.
