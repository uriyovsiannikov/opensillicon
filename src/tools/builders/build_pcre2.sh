#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=10.49
sha256=53c156e1ba416a20da8e65395daa132da0d80e76910424caca3fcdae7831d384
base="$root/src/build/pcre2"
archive="$base/download/pcre2-$version.tar.bz2"
source="$base/source"
build="$base/build"
output="$base/lib/libpcre2-8.a"
url="https://github.com/PCRE2Project/pcre2/releases/download/pcre2-$version/pcre2-$version.tar.bz2"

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
common_cpp="-DOPEN_SILLICON -nostdinc -I$gcc_include -I$root/src/build/musl/sysroot/include -I$root/src/user/thirdparty/musl/opensillicon/overlay"
common_c='-D_POSIX_C_SOURCE=200809L -std=c11 -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone'

mkdir -p "$build"
cd "$build"
CPPFLAGS="$common_cpp" CFLAGS="$common_c" \
	build_component "LIB PCRE2 $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-jit --enable-unicode --disable-pcre2-16 --disable-pcre2-32
build_component "LIB PCRE2 $version build" make -j2 libpcre2-8.la
build_component "LIB PCRE2 $version install" make \
	install-libLTLIBRARIES install-nodist_includeHEADERS \
	install-includeHEADERS install-pkgconfigDATA DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libpcre2-8.a" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc; target /usr paths in .la are not host paths.
rm -f "$base/stage/usr/lib/libpcre2-8.la"
