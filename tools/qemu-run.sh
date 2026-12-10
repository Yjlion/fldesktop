#!/bin/sh
# Starts a fldesktop VM in a container, for checking the boot splash, the
# login screen and the lock screen. Drive it with tools/qemu-ctl.py (also run
# inside the container, see below).
#
# usage: qemu-run.sh [options]
#   -d disk.qcow2   disk image inside the volume (default test.qcow2)
#   -c live.iso     also attach this ISO as a CD (and boot from it with -C)
#   -C              boot the CD
#   -b              legacy BIOS instead of UEFI
#   -g vga          QEMU display device (default virtio-vga; std, qxl, ...)
#   -r WxH          display size for virtio-vga (default 1920x1080)
#   -s dir          host directory shared with the guest as 9p tag "share"
#   -v volume       Docker volume holding the images (default fld-vm)
#   -i image        Docker image with qemu, OVMF and python3 (default fld-qemu)
#   -n name         container name (default fld-vm-run)
#   -o dir          host directory for screenshots and serial.log, /out in
#                   the container (default ./qemu-out)
#
# The image is debian:trixie with qemu-system-x86, qemu-utils, ovmf, python3
# and imagemagick; the volume holds the disk images (a qcow2 overlay of an
# installed system is a good test.qcow2) and the UEFI variables.
#
# With virtio-vga (no 3D) QEMU shows the guest's screen only where the kernel
# flushes it, and parts of older frames stay on the screen: the lock screen
# seemed late and the greeter sometimes stayed black at boot. -g std shows
# what the guest draws.
#
# The container keeps running until the VM powers off. Then:
#   docker exec fld-vm-run python3 /tools/qemu-ctl.py shot /out/boot.png
#   docker exec fld-vm-run python3 /tools/qemu-ctl.py strip /out/boot 60 0.5
#   docker exec fld-vm-run python3 /tools/qemu-ctl.py type 'password\n'
#   docker exec fld-vm-run python3 /tools/qemu-ctl.py sh 'cat /proc/cmdline'
# "sh" needs a root shell on the serial port: boot once with
# systemd.debug_shell=/dev/ttyS0 on the kernel command line (e in the GRUB
# menu), or enable debug-shell.service with TTYPath=/dev/ttyS0 in the guest.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
disk=test.qcow2 cd='' bootcd='' bios='' vga=virtio-vga res=1920x1080 share=''
volume=fld-vm image=fld-qemu name=fld-vm-run out=$PWD/qemu-out
while getopts d:c:Cbg:r:s:v:i:n:o: opt; do
	case $opt in
	d) disk=$OPTARG ;;
	c) cd=$OPTARG ;;
	C) bootcd=1 ;;
	b) bios=1 ;;
	g) vga=$OPTARG ;;
	r) res=$OPTARG ;;
	s) share=$(cd "$OPTARG" && pwd) ;;
	v) volume=$OPTARG ;;
	i) image=$OPTARG ;;
	n) name=$OPTARG ;;
	o) out=$OPTARG ;;
	*) sed -n '6,19p' "$0" >&2; exit 2 ;;
	esac
done
mkdir -p "$out"
out=$(cd "$out" && pwd)
xres=${res%x*} yres=${res#*x}

set -- -enable-kvm -machine q35 -cpu host -m 4G -smp 4 \
	-drive "file=/vm/$disk,if=virtio,format=qcow2" \
	-netdev user,id=n0 -device virtio-net-pci,netdev=n0 \
	-device qemu-xhci -device usb-tablet \
	-audiodev none,id=a0 \
	-display none -vnc :0 \
	-monitor unix:/run/qemu-mon.sock,server,nowait \
	-chardev socket,id=s0,path=/run/qemu-serial.sock,server=on,wait=off,logfile=/out/serial.log \
	-serial chardev:s0
case $vga in
virtio-vga) set -- "$@" -device "virtio-vga,xres=$xres,yres=$yres" ;;
*) set -- "$@" -vga "$vga" ;;
esac
if [ -z "$bios" ]; then
	# a copy of the variables store per disk, so boot entries persist
	vars=/vm/${disk%.qcow2}-vars.fd
	set -- "$@" -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
		-drive "if=pflash,format=raw,file=$vars"
	init="[ -f $vars ] || cp /usr/share/OVMF/OVMF_VARS_4M.fd $vars;"
else
	init=
fi
[ -n "$cd" ] && set -- "$@" -drive "file=/vm/$cd,media=cdrom,readonly=on"
[ -n "$bootcd" ] && set -- "$@" -boot d
mounts="-v $volume:/vm -v $out:/out -v $here:/tools:ro"
if [ -n "$share" ]; then
	set -- "$@" -virtfs "local,path=/share,mount_tag=share,security_model=none,readonly=on"
	mounts="$mounts -v $share:/share:ro"
fi
# shellcheck disable=SC2086
docker run -d --rm --name "$name" --device /dev/kvm $mounts "$image" \
	sh -c "$init exec qemu-system-x86_64 \"\$@\"" qemu "$@"
