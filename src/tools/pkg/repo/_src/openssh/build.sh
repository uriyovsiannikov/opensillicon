#!/bin/sh
# Experimental build only; see README.md before use.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../../../../.." && pwd)
dynamic_flags=$(cat "$root/src/mk/dynamic.flags")
src="$root/src/tools/pkg/repo/_src/openssh/upstream"
out="$root/src/build/openssh-port"
cc=${CC:-gcc}
make -C "$root" src/build/musl/sysroot/lib/libc.so.1 src/build/libz/libz.a
mkdir -p "$out"
# Git checkouts can make configure.ac newer than the distributed configure.
# Regenerate in a disposable copy so the vendored sources stay untouched.
for input in "$src/configure.ac" "$src"/m4/*.m4; do
 if [ "$input" -nt "$src/configure" ]; then
  mkdir -p "$out/source"
  cp -R "$src/." "$out/source/"
  src="$out/source"
  (cd "$src" && autoreconf -fi)
  break
 fi
done
# Autoconf normally executes its first test binary even with --host. Such a
# target binary can hang on Linux, so force its cross-compilation branch.
sed '0,/if test "$cross_compiling" != yes; then/s//cross_compiling=yes\nif test "$cross_compiling" != yes; then/' "$src/configure" > "$out/configure"
chmod +x "$out/configure"
cd "$out"
"$cc" -O2 -mno-red-zone -fno-stack-protector -fPIC -nostdinc \
 -isystem "$root/src/build/musl/sysroot/include" -isystem "$($cc -print-file-name=include)" \
 -c "$root/src/tools/pkg/repo/_src/openssh/ppoll.c" -o "$out/opensillicon-ppoll.o"
# GCC can still search its own installation prefix with --sysroot.
# The target has no libmd or libbsd, so use upstream's bundled fallback.
ac_cv_search_SHA256Update=no \
CC="$cc" CFLAGS="-O2 -mno-red-zone -fno-stack-protector -fPIC -U__linux__ -DOPEN_SILLICON -DNO_SA_RESTART -nostdinc -isystem $root/src/build/musl/sysroot/include -isystem $root/src/tools/pkg/repo/_src/twm/deps/libz -isystem $($cc -print-file-name=include)" \
LDFLAGS="--sysroot=$root/src/build/musl/sysroot $dynamic_flags -pie $root/src/build/musl/sysroot/lib/Scrt1.o $out/opensillicon-ppoll.o -L$root/src/build/libz -L$root/src/build/musl/sysroot/lib" \
LIBS='-l:libc.so.1 -lgcc' ./configure --srcdir="$src" --build=x86_64-pc-linux-gnu --host=x86_64-unknown-none --prefix=/usr --sysconfdir=/etc/ssh --libexecdir=/usr/libexec --without-openssl --without-pam --without-hardening --without-zlib-version-check --disable-pkcs11 --disable-security-key > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
make clean > clean.log 2>&1
"$cc" -O2 -mno-red-zone -fno-stack-protector -fPIC -nostdinc \
 -isystem "$root/src/build/musl/sysroot/include" -isystem "$($cc -print-file-name=include)" \
 -c "$root/src/tools/pkg/repo/_src/openssh/ppoll.c" -o "$out/opensillicon-ppoll.o"
make -j"${JOBS:-4}" ssh ssh-keygen scp sftp ssh-agent ssh-add sshd sshd-session sshd-auth sftp-server > build.log 2>&1 || { tail -60 build.log; exit 1; }
