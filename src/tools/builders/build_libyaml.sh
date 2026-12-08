#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"
base="$root/src/build/libyaml"
archive="$base/download/yaml-0.2.5.tar.gz"
mkdir -p "$base/download"
if [ ! -f "$archive" ]; then
 curl --fail --location --retry 3 https://pyyaml.org/download/libyaml/yaml-0.2.5.tar.gz -o "$archive.tmp"
 mv "$archive.tmp" "$archive"
fi
printf '%s  %s\n' c642ae9b75fee120b2d96c712538bd2cf283228d2337df2cf2988e3c02678ef4 "$archive" | sha256sum -c -
if [ ! -f "$base/source/CMakeLists.txt" ]; then
 mkdir -p "$base/source"
 tar -xzf "$archive" -C "$base/source" --strip-components=1
fi
host_cc=${CC:-gcc}
gcc_include=$($host_cc -print-file-name=include)
build_triplet=$(sh "$base/source/config/config.guess")
common_cpp="-U__linux__ -U__gnu_linux__ -Ulinux -DOPEN_SILLICON -nostdinc -I$gcc_include -I$root/src/build/musl/sysroot/include -I$root/src/user/thirdparty/musl/opensillicon/overlay"
common_c='-D_POSIX_C_SOURCE=200809L -std=c11 -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -m64 -mno-red-zone'

build="$base/autotools-build"
mkdir -p "$build"
cd "$build"
native_deps=
LDFLAGS="-nostdlib -static -no-pie -L$root/src/build/musl/sysroot/lib -Wl,-T,$root/src/user/c_linker.ld -Wl,$root/src/build/musl/sysroot/lib/crt1.o" \
LIBS="-Wl,--start-group $native_deps -L$root/src/build/musl/sysroot/lib -lc -lgcc -Wl,--end-group" \
CPPFLAGS="$common_cpp " CFLAGS="$common_c" \
	build_component "LIB yaml 0.2.5 configure" \
	"$base/source/configure" --build="$build_triplet" --host=x86_64-elf \
	--prefix=/usr --disable-shared --enable-static \
	--disable-silent-rules
build_component "LIB yaml 0.2.5 build" make -j4
build_component "LIB yaml 0.2.5 install" make \
	install DESTDIR="$base/stage"
touch "$base/.ready"

# Static consumers use .a and .pc, without target /usr libtool paths.
rm -f "$base/stage/usr/lib/libyaml.la"
