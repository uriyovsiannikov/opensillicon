#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=2.80.5
sha256=9f23a9de803c695bbfde7e37d6626b18b9a83869689dd79019bf3ae66c3e6771
base="$root/src/build/glib"
archive="$base/download/glib-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/glib/2.80/glib-$version.tar.xz"

mkdir -p "$base/download" "$base/lib"
if [ ! -f "$archive" ]; then
	curl --fail --location --retry 3 "$url" -o "$archive.tmp"
	mv "$archive.tmp" "$archive"
fi
printf '%s  %s\n' "$sha256" "$archive" | sha256sum -c -

if [ ! -f "$source/meson.build" ]; then
	new_source="$base/source.tmp.$$"
	trap 'rm -rf "$new_source"' EXIT HUP INT TERM
	rm -rf "$new_source"
	mkdir -p "$new_source"
	tar -xJf "$archive" -C "$new_source" --strip-components=1
	rm -rf "$source"
	mv "$new_source" "$source"
	trap - EXIT HUP INT TERM
fi

# Optional locally unpacked host tools, shared with the existing X11 ports.
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH
for directory in "$root/src/build/host-tools/python" "$root"/src/build/host-tools/root/usr/lib/python*/site-packages "$root"/src/build/host-tools/root/usr/lib/python*; do
 if [ -d "$directory" ]; then PYTHONPATH="$directory${PYTHONPATH:+:$PYTHONPATH}"; fi
done
export PYTHONPATH
python3 -c 'import packaging'
python3 - "$root" "${CC:-gcc}" "${CXX:-g++}" <<'PYTHON'
import sys, subprocess
from pathlib import Path
root=Path(sys.argv[1]); base=root/'src/build/glib'
(base/'pkgconfig').mkdir(exist_ok=True)
for name,dep in [('libffi','libffi'),('libpcre2-8','pcre2')]:
 src=root/f'src/build/{dep}/stage/usr/lib/pkgconfig/{name}.pc'
 (base/f'pkgconfig/{name}.pc').write_text(src.read_text().replace('prefix=/usr',f'prefix={root}/src/build/{dep}/stage/usr'))
(base/'pkgconfig/zlib.pc').write_text(f"""Name: zlib
Description: OpenSillicon static zlib
Version: 1.3.2
Libs: {root}/src/build/libz/libz.a
Cflags: -I{root}/src/tools/pkg/repo/_src/twm/deps/libz
""")
inc=subprocess.check_output([sys.argv[2],'-print-file-name=include'],text=True).strip()
cargs=['-U__linux__','-Ulinux','-U__gnu_linux__','-DOPEN_SILLICON','-nostdinc','-I'+inc,'-I'+str(root/'src/build/musl/sysroot/include'),'-O2','-fno-pie','-mno-red-zone','-fno-stack-protector']
link=['-nostdlib','-static','-no-pie','-L'+str(root/'src/build/musl/sysroot/lib'),'-Wl,-T,'+str(root/'src/user/c_linker.ld'),str(root/'src/build/musl/sysroot/lib/crt1.o'),'-Wl,--start-group',str(root/'src/build/musl/sysroot/lib/libc.a'),'-lgcc','-Wl,--end-group']
(base/'cross.ini').write_text(f"""[binaries]
c = '{sys.argv[2]}'
cpp = '{sys.argv[3]}'
ar = 'ar'
strip = 'strip'
pkg-config = 'pkg-config'
[host_machine]
system = 'opensillicon'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
[properties]
needs_exe_wrapper = true
pkg_config_libdir = ['{base}/pkgconfig']
have_c99_vsnprintf = true
have_c99_snprintf = true
have_unix98_printf = true
have_strlcpy = true
[built-in options]
c_args = {cargs!r}
cpp_args = {cargs!r}
c_link_args = {link!r}
cpp_link_args = {link!r}
""")
PYTHON
PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
build_component 'LIB GLib configure' meson setup --reconfigure "$build" "$source" \
 --cross-file "$base/cross.ini" --prefix=/usr --libdir=lib \
 --default-library=static --wrap-mode=nodownload -Dtests=false \
 -Dintrospection=disabled -Dnls=disabled -Dman-pages=disabled \
 -Dlibmount=disabled -Dselinux=disabled -Dxattr=false -Dlibelf=disabled
build_component 'LIB GLib build' ninja -C "$build" -j4
build_component 'LIB GLib install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
