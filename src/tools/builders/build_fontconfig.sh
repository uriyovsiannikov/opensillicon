#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH

version=2.15.0
sha256=63a0658d0e06e0fa886106452b58ef04f21f58202ea02a94c39de0d3335d7c0e
base="$root/src/build/fontconfig"
archive="$base/download/fontconfig-$version.tar.xz"
source="$base/source"
build="$base/build"
output="$base/lib/libfontconfig.a"
url="https://www.freedesktop.org/software/fontconfig/release/fontconfig-$version.tar.xz"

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
x="$root/src/build/x11/prefix"
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$x/lib/pkgconfig" PKG_CONFIG_SYSROOT_DIR=
# These musl symbols exist, but the native ABI has no filesystem-type query.
ac_cv_func_fstatfs=no ac_cv_func_fstatvfs=no \
FREETYPE_CFLAGS="-I$x/include/freetype2" \
FREETYPE_LIBS="-L$x/lib -lfreetype -lpng16 -L$root/src/build/libz -lz -L$root/src/build/musl/sysroot/lib -lc -lgcc" \
EXPAT_CFLAGS="-I$root/src/build/expat/stage/usr/include" \
EXPAT_LIBS="-L$root/src/build/expat/stage/usr/lib -lexpat -L$root/src/build/musl/sysroot/lib -lc -lgcc" \
LDFLAGS="-nostdlib -static -no-pie -L$root/src/build/musl/sysroot/lib -Wl,-T,$root/src/user/c_linker.ld -Wl,$root/src/build/musl/sysroot/lib/crt1.o" \
LIBS="-L$x/lib -lfreetype -lpng16 -L$root/src/build/libz -lz -L$root/src/build/expat/stage/usr/lib -lexpat -L$root/src/build/musl/sysroot/lib -lc -lgcc" \
CPPFLAGS="$common_cpp" CFLAGS="$common_c -D_GNU_SOURCE" \
	build_component "LIB fontconfig $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-docs --disable-nls --with-default-fonts=/usr/share/fonts
build_component "LIB fontconfig $version build" make -j4
build_component "LIB fontconfig $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/lib/libfontconfig.a" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc, without target /usr libtool paths.
rm -f "$base/stage/usr/lib/libfontconfig.la"
