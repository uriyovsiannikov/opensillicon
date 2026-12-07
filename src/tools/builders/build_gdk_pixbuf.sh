#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=2.42.12
sha256=b9505b3445b9a7e48ced34760c3bcb73e966df3ac94c95a148cb669ab748e3c7
base="$root/src/build/gdk-pixbuf"
archive="$base/download/gdk-pixbuf-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/gdk-pixbuf/2.42/gdk-pixbuf-$version.tar.xz"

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

# Meson static archive merging does not propagate loader libraries to tools.
# Retain the actual PNG/JPEG dependencies in the public build dependency.
python3 - "$source/gdk-pixbuf/meson.build" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]); s=p.read_text()
s=s.replace('  dependencies: gdk_pixbuf_deps,',
            '  dependencies: gdk_pixbuf_deps + loaders_deps,')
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
 "$root/src/build/glib/stage/usr" "$root/src/build/x11/prefix"
# Existing static X11 image libraries supply PNG and JPEG, with no host lookup.
cp "$base/pkgconfig/libpng16.pc" "$base/pkgconfig/libpng.pc"
cat > "$base/pkgconfig/libjpeg.pc" <<EOF
Name: libjpeg
Description: OpenSillicon static libjpeg-turbo
Version: 3.2.0
Libs: -L$root/src/build/x11/prefix/lib -ljpeg
Cflags: -I$root/src/build/x11/prefix/include
EOF

PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(sed -n 's/^c_args = //p' "$base/cross.ini")
build_component 'LIB GdkPixbuf configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dintrospection=disabled -Dgtk_doc=false -Ddocs=false -Dman=false \
 -Dgio_sniffing=false -Dtests=false -Dinstalled_tests=false -Dbuiltin_loaders=all \
 -Dpng=enabled -Djpeg=enabled -Dgif=enabled -Dothers=enabled -Dtiff=disabled
build_component 'LIB GdkPixbuf build' ninja -C "$build" -j4
build_component 'LIB GdkPixbuf install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
