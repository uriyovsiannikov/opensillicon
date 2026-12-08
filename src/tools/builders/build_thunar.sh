#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH

version=4.20.0
sha256=27731a76f3aecf3752b1ca35afad89e264c52244f70083d933507dd4a17548b0
base="$root/src/build/thunar"
archive="$base/download/thunar-$version.tar.bz2"
source="$base/source"
build="$base/build"
output="$base/Thunar"
url="https://archive.xfce.org/src/xfce/thunar/4.20/thunar-$version.tar.bz2"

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

patch_file="$root/src/tools/builders/patches/thunar-opensillicon-static.patch"
if patch -d "$source" -p1 --dry-run < "$patch_file" >/dev/null 2>&1; then
 patch -d "$source" -p1 < "$patch_file"
else
 patch -d "$source" -R -p1 --dry-run < "$patch_file" >/dev/null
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
 "$root/src/build/xrender/stage/usr" "$root/src/build/xrandr/stage/usr" "$root/src/build/libxfce4ui/stage/usr" "$root/src/build/libxfce4windowing/stage/usr" "$root/src/build/libwnck/stage/usr" "$root/src/build/libdisplay-info/stage/usr" "$root/src/build/garcon/stage/usr" "$root/src/build/exo/stage/usr"
# Thunar's Makefile queries this pkg-config variable directly, even during
# config.status dependency generation. It must name a host executable.
python3 - "$base/pkgconfig/gio-2.0.pc" <<'PYHOST'
import re,sys
from pathlib import Path
p=Path(sys.argv[1]);s=p.read_text()
s=re.sub(r'^glib_compile_resources=.*$', 'glib_compile_resources=/usr/bin/glib-compile-resources', s, flags=re.M)
p.write_text(s)
PYHOST
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$base/pkgconfig" PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG='pkg-config --static'
native_deps=$(pkg-config --libs --static gio-2.0 gtk+-3.0 libxfce4util-1.0 libxfconf-0 libxfce4ui-2 libxfce4kbd-private-3 libxfce4windowing-0 libxfce4windowingui-0 garcon-gtk3-1 exo-2)
GDBUS_CODEGEN="$root/src/build/glib/stage/usr/bin/gdbus-codegen" GLIB_COMPILE_RESOURCES=/usr/bin/glib-compile-resources GLIB_GENMARSHAL=/usr/bin/glib-genmarshal GLIB_MKENUMS=/usr/bin/glib-mkenums \
LDFLAGS="-nostdlib -static -no-pie -L$root/src/build/musl/sysroot/lib -Wl,-T,$root/src/user/c_linker.ld -Wl,$root/src/build/musl/sysroot/lib/crt1.o" \
LIBS="-Wl,--start-group $native_deps -L$root/src/build/musl/sysroot/lib -lc -lgcc -Wl,--end-group" \
CPPFLAGS="$common_cpp" CFLAGS="$common_c -D_GNU_SOURCE" \
	build_component "LIB thunar $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--x-includes="$root/src/build/x11/prefix/include" --x-libraries="$root/src/build/x11/prefix/lib" --prefix=/usr --disable-shared --enable-static \
	--disable-gudev --disable-notifications --disable-gtk-doc --disable-introspection
python3 "$root/src/tools/builders/thunar_static.py" "$source" "$build"
build_component "LIB thunar $version build" make -j4
build_component "LIB thunar $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/bin/Thunar" "$output.tmp"
mv "$output.tmp" "$output"

