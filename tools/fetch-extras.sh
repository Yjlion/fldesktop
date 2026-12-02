#!/bin/sh
# Downloads the upstream sources of the optional browsers (extras/sources.txt)
# into third_party/ (or $1) and checks their SHA-256 sums.
#   tools/fetch-extras.sh [DIR] [NAME...]
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-$top/third_party}
[ $# -gt 0 ] && shift
mkdir -p "$dir"
grep -v '^#' "$top/extras/sources.txt" | while read -r name file url sha; do
	[ -n "$name" ] || continue
	if [ $# -gt 0 ]; then
		case " $* " in *" $name "*) ;; *) continue ;; esac
	fi
	out="$dir/$file"
	if [ -f "$out" ] && echo "$sha  $out" | sha256sum -c --status; then
		echo "$file: present"
		continue
	fi
	echo "$file: downloading $url"
	curl -fL --retry 4 --retry-delay 5 -o "$out.part" "$url"
	if ! echo "$sha  $out.part" | sha256sum -c --status; then
		echo "$file: checksum mismatch" >&2
		rm -f "$out.part"
		exit 1
	fi
	mv "$out.part" "$out"
done
