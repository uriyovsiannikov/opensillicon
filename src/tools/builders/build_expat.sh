#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"
base="$root/src/build/expat"
source="$root/src/tools/pkg/repo/_src/netsurf/deps/expat"
cc=${CC:-gcc}
include=$($cc -print-file-name=include)
flags="-U__linux__ -Ulinux -U__gnu_linux__ -DOPEN_SILLICON -nostdinc -I$include -I$root/src/build/musl/sysroot/include -O2 -fno-stack-protector -fno-pie -mno-red-zone"
build_component 'LIB Expat configure' cmake -S "$source" -B "$base/build" \
 -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
 -DCMAKE_C_BYTE_ORDER=LITTLE_ENDIAN -DCMAKE_C_COMPILER="$cc" \
 -DCMAKE_C_FLAGS="$flags" -DCMAKE_INSTALL_PREFIX=/usr \
 -DEXPAT_SHARED_LIBS=OFF -DEXPAT_BUILD_TOOLS=OFF -DEXPAT_BUILD_EXAMPLES=OFF \
 -DEXPAT_BUILD_TESTS=OFF -DEXPAT_BUILD_DOCS=OFF -DEXPAT_WITH_GETRANDOM=OFF \
 -DEXPAT_WITH_SYS_GETRANDOM=OFF -DEXPAT_DEV_URANDOM=ON
build_component 'LIB Expat build' cmake --build "$base/build" -j4
DESTDIR="$base/stage" build_component 'LIB Expat install' cmake --install "$base/build"

# Static consumers use .a and .pc, without target /usr libtool paths.
rm -f "$base/stage/usr/lib/libexpat.la"
