#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=4.20.0
sha256=56f29b1d79606fb00a12c83ef4ece12877d2b22bf1acaaff89537fbe8e939f68
base="$root/src/build/libxfce4windowing"
archive="$base/download/libxfce4windowing-$version.tar.bz2"
source="$base/source"
build="$base/build"
url="https://archive.xfce.org/src/xfce/libxfce4windowing/4.20/libxfce4windowing-$version.tar.bz2"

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
	tar -xjf "$archive" -C "$new_source" --strip-components=1
	rm -rf "$source"
	mv "$new_source" "$source"
	trap - EXIT HUP INT TERM
fi

# The release's generator runs on the build host.
sh "$root/src/tools/builders/build_xfce_dev_tools.sh"

# Optional locally unpacked host tools, shared with the existing X11 ports.
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH
for directory in "$root/src/build/host-tools/python" "$root"/src/build/host-tools/root/usr/lib/python*/site-packages "$root"/src/build/host-tools/root/usr/lib/python*; do
 if [ -d "$directory" ]; then PYTHONPATH="$directory${PYTHONPATH:+:$PYTHONPATH}"; fi
done
export PYTHONPATH
python3 -c 'import packaging'
OPENSILLICON_SYSTEM_C_HEADERS=1 python3 "$root/src/tools/builders/meson_cross.py" "$root" "${CC:-gcc}" "${CXX:-g++}" "$base" \
 "$root/src/build/glib/stage/usr" "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr" "$root/src/build/libxfce4util/stage/usr" \
 "$root/src/build/xfconf/stage/usr" "$root/src/build/gtk3/stage/usr" \
 "$root/src/build/pango/stage/usr" "$root/src/build/cairo/stage/usr" \
 "$root/src/build/gdk-pixbuf/stage/usr" "$root/src/build/atk/stage/usr" \
 "$root/src/build/at-spi2-core/stage/usr" "$root/src/build/at-spi2-atk/stage/usr" \
 "$root/src/build/libepoxy/stage/usr" "$root/src/build/dbus/stage/usr" \
 "$root/src/build/harfbuzz/stage/usr" "$root/src/build/fribidi/stage/usr" \
 "$root/src/build/expat/stage/usr" "$root/src/build/fontconfig/stage/usr" \
 "$root/src/build/pixman/stage/usr" "$root/src/build/x11/prefix" \
 "$root/src/build/xrender/stage/usr" "$root/src/build/xrandr/stage/usr" "$root/src/build/libwnck/stage/usr" "$root/src/build/libdisplay-info/stage/usr"
PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
unset PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(sed -n 's/^c_args = //p' "$base/cross.ini")
build_component 'LIB libxfce4windowing configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dintrospection=false -Dgtk-doc=false -Dx11=enabled -Dwayland=disabled -Dtests=false
build_component 'LIB libxfce4windowing build' ninja -C "$build" -j4
build_component 'LIB libxfce4windowing install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
