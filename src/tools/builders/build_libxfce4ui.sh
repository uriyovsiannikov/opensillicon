#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH

version=4.20.0
sha256=75e8996984f20375aadecd5c16f5147c211ed0bd26d7861ab0257561eb76eaee
base="$root/src/build/libxfce4ui"
archive="$base/download/libxfce4ui-$version.tar.bz2"
source="$base/source"
build="$base/build"
output="$base/lib/libxfce4ui-2.a"
url="https://archive.xfce.org/src/xfce/libxfce4ui/4.20/libxfce4ui-$version.tar.bz2"

mkdir -p "$base/download" "$base/lib"
if [ ! -f "$archive" ]; then
	curl --fail --location --retry 3 "$url" -o "$archive.tmp"
	mv "$archive.tmp" "$archive"
fi
printf '%s  %s\n' "$sha256" "$archive" | sha256sum -c -

if [ ! -f "$source/configure" ]; then
	new_source="$base/source.tmp.$$"
	trap 'rm -rf "$new_source"' EXIT HUP INT TERM
	rm -rf "$new_source"
	mkdir -p "$new_source"
	tar -xjf "$archive" -C "$new_source" --strip-components=1
	rm -rf "$source"
	mv "$new_source" "$source"
	trap - EXIT HUP INT TERM
fi

resource_patch="$root/src/tools/builders/patches/libxfce4ui-static-dialog-resource.patch"
if patch -d "$source" -p1 --forward --dry-run < "$resource_patch" >/dev/null 2>&1; then
	patch -d "$source" -p1 < "$resource_patch"
else
	patch -d "$source" -p1 --reverse --dry-run < "$resource_patch" >/dev/null
fi

host_cc=${CC:-gcc}
gcc_include=$($host_cc -print-file-name=include)
build_triplet=$(sh "$source/config.guess")
common_cpp="-U__linux__ -U__gnu_linux__ -Ulinux -DOPEN_SILLICON -nostdinc -I$gcc_include -I$root/src/build/musl/sysroot/include -I$root/src/user/thirdparty/musl/opensillicon/overlay"
common_c='-D_POSIX_C_SOURCE=200809L -std=c11 -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone'

mkdir -p "$build"
cd "$build"
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH
python3 "$root/src/tools/builders/meson_cross.py" "$root" "$host_cc" "${CXX:-g++}" "$base" \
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
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$base/pkgconfig" PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG='pkg-config --static'
native_deps=$(pkg-config --libs --static gio-2.0 gtk+-3.0 libxfce4util-1.0 libxfconf-0)
LDFLAGS="-nostdlib -static -no-pie -L$root/src/build/musl/sysroot/lib -Wl,-T,$root/src/user/c_linker.ld -Wl,$root/src/build/musl/sysroot/lib/crt1.o" \
LIBS="-Wl,--start-group $native_deps -L$root/src/build/musl/sysroot/lib -lc -lgcc -Wl,--end-group" \
CPPFLAGS="$common_cpp" CFLAGS="$common_c -D_GNU_SOURCE" \
	build_component "LIB libxfce4ui $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-gtk-doc --disable-introspection --disable-vala --enable-x11 --disable-wayland --enable-libsm --disable-startup-notification --disable-gladeui2 --disable-gudev --disable-libgtop
build_component "LIB libxfce4ui $version build" make -j4
build_component "LIB libxfce4ui $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libxfce4ui-2.a" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc; target /usr paths in .la are not host paths.
rm -f "$base/stage/usr/lib/libxfce4ui-2.la" "$base/stage/usr/lib/libxfce4kbd-private-3.la"

python3 - "$base" <<'PYBUILD'
import sys
from pathlib import Path
base=Path(sys.argv[1]); prefix=base/'stage/usr'
for src in (prefix/'lib/pkgconfig').glob('*.pc'):
 text=src.read_text()
 if src.name=='libxfce4ui-2.pc' and 'Requires.private:' not in text:
  text+='Requires.private: sm ice\n'
  src.write_text(text)
 (base/'pkgconfig'/src.name).write_text(text.replace('prefix=/usr','prefix='+str(prefix)))
PYBUILD
