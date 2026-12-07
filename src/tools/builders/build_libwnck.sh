#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=43.0
sha256=905bcdb85847d6b8f8861e56b30cd6dc61eae67ecef4cd994a9f925a26a2c1fe
base="$root/src/build/libwnck"
archive="$base/download/libwnck-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/libwnck/43/libwnck-$version.tar.xz"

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

# Upstream hard-codes shared_library; respect the static-only target choice.
python3 - "$source/libwnck/meson.build" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]);s=p.read_text().replace('libwnck_lib = shared_library(', 'libwnck_lib = library(')
old="""libwnck_ldflags = [
  '-Wl,--version-script,@0@/@1@'.format(meson.current_source_dir(), mapfile),
]"""
s=s.replace(old,"""libwnck_ldflags = []
if get_option('default_library') != 'static'
  libwnck_ldflags += '-Wl,--version-script,@0@/@1@'.format(meson.current_source_dir(), mapfile)
endif""")
p.write_text(s)
# An archive constructor is not retained unless a normal object references it.
p=Path(sys.argv[1]).parent / 'util.c'
s=p.read_text()
if '  libwnck_get_resource ();' not in s:
 s=s.replace('void\n_wnck_init (void)', 'GResource *libwnck_get_resource (void);\n\nvoid\n_wnck_init (void)')
 s=s.replace('      bindtextdomain (GETTEXT_PACKAGE, WNCK_LOCALEDIR);', '      libwnck_get_resource ();\n      bindtextdomain (GETTEXT_PACKAGE, WNCK_LOCALEDIR);')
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
 "$root/src/build/glib/stage/usr" "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr" "$root/src/build/libxfce4util/stage/usr" \
 "$root/src/build/xfconf/stage/usr" "$root/src/build/gtk3/stage/usr" \
 "$root/src/build/pango/stage/usr" "$root/src/build/cairo/stage/usr" \
 "$root/src/build/gdk-pixbuf/stage/usr" "$root/src/build/atk/stage/usr" \
 "$root/src/build/at-spi2-core/stage/usr" "$root/src/build/at-spi2-atk/stage/usr" \
 "$root/src/build/libepoxy/stage/usr" "$root/src/build/dbus/stage/usr" \
 "$root/src/build/harfbuzz/stage/usr" "$root/src/build/fribidi/stage/usr" \
 "$root/src/build/expat/stage/usr" "$root/src/build/fontconfig/stage/usr" \
 "$root/src/build/pixman/stage/usr" "$root/src/build/x11/prefix" \
 "$root/src/build/xrender/stage/usr" "$root/src/build/xrandr/stage/usr"
PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
unset PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(sed -n 's/^c_args = //p' "$base/cross.ini")
build_component 'LIB libwnck configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dintrospection=disabled -Dgtk_doc=false -Dstartup_notification=disabled -Dinstall_tools=true
build_component 'LIB libwnck build' ninja -C "$build" -j4
build_component 'LIB libwnck install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
