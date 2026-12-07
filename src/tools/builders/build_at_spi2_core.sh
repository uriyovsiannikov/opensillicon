#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=2.38.0
sha256=84e36c3fe66862133f5fe229772b76aa2526e10de5014a3778f2fa46ce550da5
base="$root/src/build/at-spi2-core"
archive="$base/download/at-spi2-core-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/at-spi2-core/2.38/at-spi2-core-$version.tar.xz"

mkdir -p "$base/download" "$base/lib"
if [ ! -f "$archive" ]; then
	curl --fail --location --retry 3 "$url" -o "$archive.tmp"
	mv "$archive.tmp" "$archive"
fi
printf '%s  %s\n' "$sha256" "$archive" | sha256sum -c -

if [ ! -f "$source/meson.build" ]; then
	new_source="$base/source.tmp.$$"
	trap 'rm -rf "$new_source"' EXIT HUP INT TERM
	rm -rf "$new_source"
	mkdir -p "$new_source"
	tar -xJf "$archive" -C "$new_source" --strip-components=1
	rm -rf "$source"
	mv "$new_source" "$source"
	trap - EXIT HUP INT TERM
fi

# Optional locally unpacked host tools, shared with the existing X11 ports.
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH
for directory in "$root/src/build/host-tools/python" "$root"/src/build/host-tools/root/usr/lib/python*/site-packages "$root"/src/build/host-tools/root/usr/lib/python*; do
 if [ -d "$directory" ]; then PYTHONPATH="$directory${PYTHONPATH:+:$PYTHONPATH}"; fi
done
export PYTHONPATH
python3 -c 'import packaging'
OPENSILLICON_SYSTEM_C_HEADERS=1 python3 "$root/src/tools/builders/meson_cross.py" "$root" "${CC:-gcc}" "${CXX:-g++}" "$base" \
 "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr" \
 "$root/src/build/glib/stage/usr" "$root/src/build/dbus/stage/usr" "$root/src/build/x11/prefix" "$root/src/build/atk/stage/usr"

PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(sed -n 's/^c_args = //p' "$base/cross.ini")
build_component 'LIB at-spi2-core configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dintrospection=no -Ddocs=false -Dx11=no -Ddbus_daemon=/usr/bin/dbus-daemon
build_component 'LIB at-spi2-core build' ninja -C "$build" -j4
build_component 'LIB at-spi2-core install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
# A private dbind log domain leaks into the generated public .pc metadata.
# Consumer projects must choose their own log domains; retain internal flags.
python3 - "$base/stage/usr/lib/pkgconfig/atspi-2.pc" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]); p.write_text(p.read_text().replace(' -DG_LOG_DOMAIN="dbind"', ''))
PYBUILD
touch "$base/.ready"
