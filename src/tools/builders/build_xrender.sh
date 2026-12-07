#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=0.9.12
sha256=b832128da48b39c8d608224481743403ad1691bf4e554e4be9c174df171d1b97
base="$root/src/build/xrender"
archive="$base/download/libXrender-$version.tar.xz"
source="$base/source"
build="$base/build"
output="$base/lib/libXrender.a"
url="https://xorg.freedesktop.org/archive/individual/lib/libXrender-$version.tar.xz"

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
	tar -xJf "$archive" -C "$new_source" --strip-components=1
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
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$root/src/build/x11/prefix/lib/pkgconfig:$root/src/build/x11/prefix/share/pkgconfig" PKG_CONFIG_SYSROOT_DIR=
CPPFLAGS="$common_cpp -I$root/src/build/x11/prefix/include" CFLAGS="$common_c" \
	build_component "LIB libXrender $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-silent-rules
build_component "LIB libXrender $version build" make -j4
build_component "LIB libXrender $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libXrender.a" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc, without target /usr libtool paths.
rm -f "$base/stage/usr/lib/libXrender.la"
