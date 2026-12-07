#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=2.38.0
sha256=cfa008a5af822b36ae6287f18182c40c91dd699c55faa38605881ed175ca464f
base="$root/src/build/at-spi2-atk"
archive="$base/download/at-spi2-atk-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/at-spi2-atk/2.38/at-spi2-atk-$version.tar.xz"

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

# GTK3 links the bridge directly. Its separate GTK2 loadable module is
# unavailable in the static-only target and is omitted from this build.
python3 - "$source/atk-adaptor/meson.build" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]); s=p.read_text()
if "atk_bridge_module = shared_module(" in s:
 a=s.index("atk_bridge_module = shared_module(")
 b=s.index("\npkgconfig =", a)
 s=s[:a]+"# OpenSillicon: GTK2 dynamic module omitted.\n"+s[b:]
p.write_text(s)
PYBUILD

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
 "$root/src/build/glib/stage/usr" "$root/src/build/dbus/stage/usr" "$root/src/build/x11/prefix" "$root/src/build/atk/stage/usr" "$root/src/build/at-spi2-core/stage/usr"

PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(sed -n 's/^c_args = //p' "$base/cross.ini")
build_component 'LIB at-spi2-atk configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dtests=false
build_component 'LIB at-spi2-atk build' ninja -C "$build" -j4
build_component 'LIB at-spi2-atk install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
