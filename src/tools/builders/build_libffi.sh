#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=3.4.8
sha256=bc9842a18898bfacb0ed1252c4febcc7e78fa139fd27fdc7a3e30d9d9356119b
base="$root/src/build/libffi"
archive="$base/download/libffi-$version.tar.gz"
source="$base/source"
build="$base/build"
output="$base/lib/libffi.a"
url="https://github.com/libffi/libffi/releases/download/v$version/libffi-$version.tar.gz"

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
	build_component "LIB libffi $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-docs --disable-multi-os-directory
build_component "LIB libffi $version build" make -j2 libffi.la
build_component "LIB libffi $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libffi.a" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc; target /usr paths in .la are not host paths.
rm -f "$base/stage/usr/lib/libffi.la"
