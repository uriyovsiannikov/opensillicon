#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../../../../.." && pwd)
make -C "$root" src/build/musl/sysroot/lib/libc.so.1
dynamic_flags=$(cat "$root/src/mk/dynamic.flags")
out="$root/src/build/cowsay"
stage="$root/src/build/pkg/cowsay-stage"
mkdir -p "$out" "$stage/usr/bin" "$stage/usr/share/licenses/cowsay"
cc=${CC:-gcc}
"$cc" -std=c11 -O2 -ffreestanding -fno-builtin -fno-stack-protector -fPIC -m64 -mno-red-zone \
	-nostdinc -I"$root/src/include" -I"$root/src/build/musl/sysroot/include" \
	-isystem "$($cc -print-file-name=include)" -c "$root/src/tools/pkg/repo/_src/cowsay/opensillicon.c" -o "$out/cowsay.o"
"$cc" $dynamic_flags -pie \
	"$root/src/build/musl/sysroot/lib/Scrt1.o" "$out/cowsay.o" "$root/src/build/musl/sysroot/lib/libc.so.1" -lgcc -o "$out/cowsay"
install -m 755 "$out/cowsay" "$stage/usr/bin/cowsay"
install -m 755 "$out/cowsay" "$stage/usr/bin/cowthink"
install -m 644 "$root/src/tools/pkg/repo/_src/cowsay/upstream/LICENSE.txt" "$stage/usr/share/licenses/cowsay/LICENSE.txt"
