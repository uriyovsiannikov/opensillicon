#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=0.42.2
sha256=ea1480efada2fd948bc75366f7c349e1c96d3297d09a3fe62626e38e234a625e
base="$root/src/build/pixman"
archive="$base/download/pixman-$version.tar.gz"
source="$base/source"
build="$base/build"
output="$base/lib/libpixman-1.a"
url="https://cairographics.org/releases/pixman-$version.tar.gz"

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
	tar -xzf "$archive" -C "$new_source" --strip-components=1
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
ac_cv_func_memfd_create=no CPPFLAGS="$common_cpp" CFLAGS="$common_c" \
	build_component "LIB pixman $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-libpng --disable-gtk --disable-openmp
build_component "LIB pixman $version build" make -C pixman -j4 libpixman-1.la
build_component "LIB pixman $version install" make -C pixman \
	install DESTDIR="$base/stage"
build_component "LIB pixman pkg-config install" make install-pkgconfigDATA DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libpixman-1.a" "$output.tmp"
mv "$output.tmp" "$output"
