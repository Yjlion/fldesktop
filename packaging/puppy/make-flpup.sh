#!/bin/sh
# Adds FLpup, a Puppy Linux with fldesktop, to a woof-CE checkout
# (https://github.com/puppylinux-woof-CE/woof-CE, branch testing):
#   woof-distro/x86_64/debian/flpup64
# It is made from woof-CE's own Wayland Puppy (dpupt64wayland, Debian trixie)
# each time, so it follows that build: labwc, sfwbar and connman are swapped
# for fldesktop (from its apt repository) and NetworkManager. Then build it as
# any Puppy:
#   ./merge2out woof-distro/x86_64/debian/flpup64
#   cd ../woof-out_* && ./0setup && ./1download && ./2createpackages && ./3builddistro
# usage: make-flpup.sh WOOF_CE_DIR [stable|devel]
set -eu

woof=${1:?usage: make-flpup.sh WOOF_CE_DIR [stable|devel]}
channel=${2:-stable}
case "$channel" in
	stable) suite=trixie ;;
	devel) suite=trixie-devel ;;
	*) echo "channel: stable or devel" >&2; exit 2 ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
base="$woof/woof-distro/x86_64/debian/dpupt64wayland"
dest="$woof/woof-distro/x86_64/debian/flpup64"
[ -f "$base/DISTRO_PKGS_SPECS-debian-trixie" ] || { echo "$base: not a woof-CE checkout with dpupt64wayland" >&2; exit 1; }

rm -rf "$dest"
cp -a "$base" "$dest"
rm -f "$dest"/release-*.yml
specs="$dest/DISTRO_PKGS_SPECS-debian-trixie"
conf="$dest/_00build.conf"

# --- DISTRO_SPECS: name and file names (flpup64save, puppy_flpup64.sfs, ...)
sed -i -e "s/^DISTRO_NAME=.*/DISTRO_NAME='FLpup64'/" \
	-e 's/dpupt64w/flpup64/g' "$dest/DISTRO_SPECS"

# --- the fldesktop apt repository (signed, but woof-CE checks no signatures:
# it reads Packages.gz over https like the Debian ones)
repo=https://yjlion.github.io/fldesktop/debian
sed -i -e "/^PKG_DOCS_DISTRO_COMPAT=\"\$/a z|$repo/dists/$suite/main/binary-\${DBIN_ARCH}/Packages.gz|Packages-debian-\${DISTRO_COMPAT_VERSION}-fldesktop" \
	-e "/^REPOS_DISTRO_COMPAT=\"\$/a z|$repo|Packages-debian-\${DISTRO_COMPAT_VERSION}-fldesktop" \
	"$dest/DISTRO_COMPAT_REPOS-debian-trixie"
[ "$(grep -c -- '-fldesktop$' "$dest/DISTRO_COMPAT_REPOS-debian-trixie")" = 2 ] ||
	{ echo "could not add the fldesktop repository" >&2; exit 1; }

# --- packages: labwc, sfwbar and connman out, fldesktop and NetworkManager in
# (zz_trixiepup64_labwc stays: despite its name it is TrixiePup's support
# files, run-as-spot, firewall_ng, quicksetup, tr..., that its fix-up scripts
# copy from; without it /usr/bin/tr is missing and rc.sysinit stops at boot)
for p in labwc labwc-puppy-deps labwc-tweaks-gtk libgnome-menu \
	sfwbar sfwbar-deps sfwbar_clipboard connman; do
	sed -i "s/^yes|$p|/no|$p|/" "$specs"
done
for p in xdg-puppy-labwc xdg-puppy-sfwbar connman-puppy connman-gtk; do
	sed -i "/^PETBUILDS=/s/ $p\\b//g" "$specs"
done
# fldesktop's parts for Puppy: not the greeter (Puppy logs in by itself), the
# polkit agent (no polkit: the session is root), Services (Puppy's init has
# no backend), Packages and Flatpak (Puppy has PPM), Firewall (firewall_ng),
# the web browser (Firefox is there). Not the fldesktop meta package
# either: it depends on the polkit agent.
fl="fldesktop-wm,fldesktop-shell,fldesktop-lock,fldesktop-l10n,fldesktop-icon-theme"
fl="$fl,fldesktop-settings,fldesktop-term,fldesktop-files,fldesktop-edit,fldesktop-view"
fl="$fl,fldesktop-calc,fldesktop-sysinfo,fldesktop-disks,fldesktop-taskmgr,fldesktop-osk"
fl="$fl,fldesktop-displays,fldesktop-diskusage,fldesktop-recorder,fldesktop-charmap"
fl="$fl,fldesktop-mixer,fldesktop-network,fldesktop-notifyd,xdg-desktop-portal-fl"
fl="$fl,fldesktop-archive,fldesktop-bluetooth,fldesktop-logs,fldesktop-paint,fldesktop-fonts"
fl="$fl,fldesktop-clock,fldesktop-welcome,fldesktop-media-player,fldesktop-docs"
fl="$fl,fldesktop-webcam,fldesktop-printers"
cat >> "$specs" <<EOF

# FLpup: fldesktop (https://github.com/Yjlion/fldesktop) and NetworkManager;
# polkit's gettext rules (polkit.its) in the devx only, for the gparted
# petbuild (woof-CE's own builds take gparted from their petbuild cache)
PKGS_SPECS_TABLE="\$PKGS_SPECS_TABLE
yes|fldesktop|$fl|exe,dev,doc,nls||deps:yes
yes|network-manager|network-manager,libnm0|exe,dev,doc,nls||deps:yes
yes|polkit-dev|libpolkit-gobject-1-dev|exe>dev,dev,doc>dev,nls>dev||deps:yes
"
EOF

# --- the session: fldesktop's own files, then build settings
mkdir -p "$dest/support/flpup"
cp -a "$here/rootfs" "$dest/support/flpup/"

# --- the bdrv (apt support: a debootstrapped Debian that apt-installs every
# compat package of the build) needs the fldesktop repository too: see
# bdrv-hook.sh. woof-CE's bdrv.sh has no hook for more repositories: add a
# line that sources ours when support/flpup has it, so other Puppies built
# from this checkout are as before.
cp "$here/../repo/fldesktop-archive-keyring.asc" "$here/bdrv-hook.sh" "$dest/support/flpup/"
echo "deb [signed-by=/usr/share/keyrings/fldesktop-archive-keyring.asc] $repo $suite main" \
	>"$dest/support/flpup/fldesktop.list"
bdrv="$woof/woof-code/support/bdrv.sh"
if ! grep -q 'support/flpup/bdrv-hook.sh' "$bdrv"; then
	[ "$(grep -c '^chroot bdrv apt-get update$' "$bdrv")" = 1 ] ||
		{ echo "$bdrv: cannot find where apt is set up" >&2; exit 1; }
	sed -i '/^chroot bdrv apt-get update$/i\
[ ! -f ../support/flpup/bdrv-hook.sh ] || . ../support/flpup/bdrv-hook.sh # FLpup (fldesktop packaging/puppy)' "$bdrv"
fi

cat >> "$conf" <<'EOF'

## FLpup: fldesktop in place of labwc (packaging/puppy/make-flpup.sh)
EXTRA_COMMANDS="$EXTRA_COMMANDS
cp -a ../../support/flpup/rootfs/. .
chmod 755 usr/bin/startfldesktop
sed -i 's/startlabwc/startfldesktop/g' root/.profile
echo -n fl-wm > etc/windowmanager
[ -e usr/bin/tr ] || ln -s busybox usr/bin/tr
grep -q '^UID_MIN' etc/login.defs 2>/dev/null && sed -i 's/^UID_MIN.*/UID_MIN 500/' etc/login.defs || echo 'UID_MIN 500' >> etc/login.defs
sed -i 's%Exec=wl-control-panel.sh%Exec=fl-settings%' usr/local/PupControl/desktop-icons root/Desktop/settings.desktop
echo 'FLpup64 System built on: $(date)' >> etc/system_build_date
"
EOF

echo "FLpup ($channel) is in $dest"
