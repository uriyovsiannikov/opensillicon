#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH

version=4.20.0
sha256=8bc43c60f1716b13cf35fc899e2a36ea9c6cdc3478a8f051220eef0f53567efd
base="$root/src/build/xfconf"
archive="$base/download/xfconf-$version.tar.bz2"
source="$base/source"
build="$base/build"
output="$base/lib/libxfconf-0.a"
url="https://archive.xfce.org/src/xfce/xfconf/4.20/xfconf-$version.tar.bz2"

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
 "$root/src/build/glib/stage/usr" "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr" "$root/src/build/libxfce4util/stage/usr"
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$base/pkgconfig" PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG='pkg-config --static'
native_deps=$(pkg-config --libs --static gio-2.0 gobject-2.0 libxfce4util-1.0)
export GDBUS_CODEGEN="$root/src/build/glib/stage/usr/bin/gdbus-codegen"
LDFLAGS="-nostdlib -static -no-pie -L$root/src/build/musl/sysroot/lib -Wl,-T,$root/src/user/c_linker.ld -Wl,$root/src/build/musl/sysroot/lib/crt1.o" \
LIBS="-Wl,--start-group $native_deps -L$root/src/build/musl/sysroot/lib -lc -lgcc -Wl,--end-group" \
CPPFLAGS="$common_cpp" CFLAGS="$common_c -D_GNU_SOURCE" \
	build_component "LIB xfconf $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-gtk-doc --disable-introspection --disable-vala --disable-gsettings-backend
# Static executable links must follow libc changes, including adapter fixes.
python3 - "$build" "$root/src/build/musl/sysroot/lib/libc.a" <<'PYBUILD'
import sys
from pathlib import Path
base=Path(sys.argv[1])
for directory,exe in [('xfconfd','xfconfd'),('xfconf-query','xfconf-query')]:
 p=base/directory/'Makefile'
 p.write_text(p.read_text()+'\n'+exe+'$(EXEEXT): '+sys.argv[2]+'\n')
PYBUILD
build_component "LIB xfconf $version build" make -j4
build_component "LIB xfconf $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libxfconf-0.a" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc; target /usr paths in .la are not host paths.
rm -f "$base/stage/usr/lib/libxfconf-0.la"
