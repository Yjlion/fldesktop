# Sourced by woof-CE's support/bdrv.sh (bash -e, in sandbox3) just before
# "apt-get update", where make-flpup.sh adds a line for it: the bdrv, a
# debootstrapped Debian that apt-installs every compat package of the build,
# also needs fldesktop's apt repository.

# the repository and the key it is signed with
install -D -m 644 ../support/flpup/fldesktop-archive-keyring.asc bdrv/usr/share/keyrings/fldesktop-archive-keyring.asc
install -D -m 644 ../support/flpup/fldesktop.list bdrv/etc/apt/sources.list.d/fldesktop.list

# It is served over https only, and debootstrap's minbase has no CA
# certificates (Debian's mirror is used over http): give apt the bundle of
# the Puppy being built, else the host's. apt otherwise only warns, skips the
# repository, and the install fails on every fldesktop package.
flpup_ca=
for f in rootfs-complete/etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt; do
	if [ -s "$f" ]; then
		flpup_ca=$f
		break
	fi
done
if [ -z "$flpup_ca" ]; then
	echo "FLpup: no CA certificates for the fldesktop repository (https)" >&2
	exit 1
fi
install -D -m 644 "$flpup_ca" bdrv/etc/ssl/certs/ca-certificates.crt
echo 'Acquire::https::CAInfo "/etc/ssl/certs/ca-certificates.crt";' > bdrv/etc/apt/apt.conf.d/00flpup-ca
unset flpup_ca f
