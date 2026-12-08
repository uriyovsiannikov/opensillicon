#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=1.0.10
sha256=3deefb7da26af9dc799b5628d929d91c9af68c78575639944db3b955f29aa029
base="$root/src/build/iceauth"
archive="$base/download/iceauth-$version.tar.xz"
source="$base/source"
build="$base/build"
output="$base/iceauth"
url="https://xorg.freedesktop.org/archive/individual/app/iceauth-$version.tar.xz"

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
python3 "$root/src/tools/builders/meson_cross.py" "$root" "$host_cc" "${CXX:-g++}" "$base" \
 "$root/src/build/x11/prefix" "$root/src/build/xrender/stage/usr"
export PKG_CONFIG_PATH= PKG_CONFIG_LIBDIR="$base/pkgconfig" PKG_CONFIG_SYSROOT_DIR=
# musl allocates a minimal nonnull block for zero-size allocation.
export xorg_cv_malloc0_returns_null=no
native_deps=$(pkg-config --libs --static ice)
LDFLAGS="-nostdlib -static -no-pie -L$root/src/build/musl/sysroot/lib -Wl,-T,$root/src/user/c_linker.ld -Wl,$root/src/build/musl/sysroot/lib/crt1.o" \
LIBS="-Wl,--start-group $native_deps -L$root/src/build/musl/sysroot/lib -lc -lgcc -Wl,--end-group" \
CPPFLAGS="$common_cpp -I$root/src/build/x11/prefix/include -I$root/src/build/xrender/stage/usr/include" CFLAGS="$common_c" \
	build_component "LIB iceauth $version configure" \
	"$source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-silent-rules
printf "\niceauth_DEPENDENCIES += %s %s\n" "$root/src/build/x11/prefix/lib/libICE.a" "$root/src/build/musl/sysroot/lib/libc.a" >> "$build/Makefile"
build_component "LIB iceauth $version build" make -j4
build_component "LIB iceauth $version install" make \
	install DESTDIR="$base/stage"
cp "$base/stage/usr/bin/iceauth" "$output.tmp"
mv "$output.tmp" "$output"

# Static consumers use .a and .pc, without target /usr libtool paths.
rm -f "$base/stage/usr/lib/iceauth.la"
