#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=2.80.5
sha256=9f23a9de803c695bbfde7e37d6626b18b9a83869689dd79019bf3ae66c3e6771
base="$root/src/build/glib"
archive="$base/download/glib-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/glib/2.80/glib-$version.tar.xz"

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

# Native peer credentials for GDBus EXTERNAL authentication.
credentials_patch="$root/src/tools/builders/patches/glib-opensillicon-credentials.patch"
if patch -d "$source" -p1 --forward --dry-run < "$credentials_patch" >/dev/null 2>&1; then
 patch -d "$source" -p1 < "$credentials_patch"
elif ! patch -d "$source" -p1 --reverse --dry-run < "$credentials_patch" >/dev/null 2>&1; then
 echo "GLib credential patch does not match the pinned source" >&2
 exit 1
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
 "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr"
PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(python3 - "$base/cross.ini" "$root/src/include" <<'PYFLAGS'
import ast,sys
from pathlib import Path
line=next(x for x in Path(sys.argv[1]).read_text().splitlines() if x.startswith('c_args = '))
print(repr(ast.literal_eval(line.split(' = ',1)[1])+['-I'+sys.argv[2]]))
PYFLAGS
)
build_component 'LIB GLib configure' meson setup --reconfigure "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload -Dtests=false \
 -Dintrospection=disabled -Dnls=disabled -Dman-pages=disabled \
 -Dlibmount=disabled -Dselinux=disabled -Dxattr=false -Dlibelf=disabled
build_component 'LIB GLib build' ninja -C "$build" -j4
build_component 'LIB GLib install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
