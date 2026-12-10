#!/bin/sh
# Builds a Debian trixie live ISO with fldesktop from the fldesktop apt
# repository (https://yjlion.github.io/fldesktop/debian).
# usage (as root, on Debian with live-build): build.sh [stable|devel] [outdir]
# Packages not released yet can be added as .deb files in
# config/packages.chroot/ before running it.
set -eu
channel=${1:-stable}
out=${2:-$PWD}
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../.." && pwd)
case "$channel" in
	stable) suite=trixie ;;
	devel) suite=trixie-devel ;;
	*) echo "channel: stable or devel" >&2; exit 2 ;;
esac
command -v lb >/dev/null || { echo "live-build is needed (apt install live-build)" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
lb config \
	--distribution trixie \
	--archive-areas "main contrib non-free-firmware" \
	--debian-installer none \
	--debootstrap-options "--include=ca-certificates" \
	--binary-images iso-hybrid \
	--iso-application "fldesktop live" \
	--iso-volume "fldesktop-live" \
	--bootappend-live "boot=live components quiet splash username=user hostname=fldesktop" \
	--apt-recommends true \
	--firmware-chroot false \
	--firmware-binary false \
	--chroot-squashfs-compression-type xz \
	--apt-indices false \
	--memtest none \
	--zsync false \
	--cache false
cp -a "$here/config/." config/
# apt fetches the https source below right after debootstrap, so the chroot
# needs ca-certificates from the start (--debootstrap-options above)
# the fldesktop repository, signed with the key fldesktop-archive-keyring has
mkdir -p config/archives
echo "deb https://yjlion.github.io/fldesktop/debian $suite main" >config/archives/fldesktop.list.chroot
cp "$top/packaging/repo/fldesktop-archive-keyring.asc" config/archives/fldesktop.key.chroot
# a smaller image: xz with 1 MiB blocks and the x86 filter (live-build
# adds -comp xz); the firmware is the list in package-lists, not all of it
export MKSQUASHFS_OPTIONS="-b 1M -Xbcj x86"
# the installer's look: the fldesktop icon and the default wallpaper
brand=config/includes.chroot/etc/calamares/branding/fldesktop
cp "$top/data/icons/hicolor/scalable/apps/fldesktop.svg" "$brand/logo.svg"
cp "$top/data/backgrounds/default.svg" "$brand/slide.svg"
lb build
mkdir -p "$out"
for f in *.iso; do
	cp "$f" "$out/fldesktop-live-$channel-$(date +%Y%m%d)-amd64.iso"
done
ls -l "$out"/fldesktop-live-*.iso
