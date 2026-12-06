#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=1.18.4
sha256=445ed8208a6e4823de1226a74ca319d3600e83f6369f99b14265006599c32ccb
base="$root/src/build/cairo"
archive="$base/download/cairo-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://cairographics.org/releases/cairo-$version.tar.xz"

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
python3 "$root/src/tools/builders/meson_cross.py" "$root" "${CC:-gcc}" "${CXX:-g++}" "$base" \
 "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr" \
 "$root/src/build/glib/stage/usr" "$root/src/build/expat/stage/usr" \
 "$root/src/build/fontconfig/stage/usr" "$root/src/build/pixman/stage/usr" \
 "$root/src/build/x11/prefix" "$root/src/build/xrender/stage/usr"

PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
build_component 'LIB Cairo configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload -Dtests=disabled \
 -Dglib=enabled -Dxlib=enabled -Dxcb=enabled -Dfreetype=enabled \
 -Dfontconfig=enabled -Dpng=enabled -Dzlib=enabled -Dspectre=disabled \
 -Dlzo=disabled -Dsymbol-lookup=disabled -Dgtk_doc=false
build_component 'LIB Cairo build' ninja -C "$build" -j4
build_component 'LIB Cairo install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
