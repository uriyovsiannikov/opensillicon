#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=1.16.0
sha256=9f8ca5eb51cbe09951aec8624b86c292990ae2428b41b856e2bed17ec65c8849
base="$root/src/build/dbus"
archive="$base/download/dbus-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://dbus.freedesktop.org/releases/dbus/dbus-$version.tar.xz"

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

# Headers expose SCM_RIGHTS vocabulary, but native ancillary FD transfer is
# not implemented. Do not advertise a transport capability the kernel lacks.
python3 - "$source/meson.build" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]); s=p.read_text()
s=s.replace("config.set('HAVE_UNIX_FD_PASSING', has_scm_rights)",
            "config.set('HAVE_UNIX_FD_PASSING', has_scm_rights and host_machine.system() != 'opensillicon')")
p.write_text(s)
PYBUILD

# Optional locally unpacked host tools, shared with the existing X11 ports.
PATH="$root/src/build/host-tools/bin:$PATH"
export PATH
for directory in "$root/src/build/host-tools/python" "$root"/src/build/host-tools/root/usr/lib/python*/site-packages "$root"/src/build/host-tools/root/usr/lib/python*; do
 if [ -d "$directory" ]; then PYTHONPATH="$directory${PYTHONPATH:+:$PYTHONPATH}"; fi
done
export PYTHONPATH
python3 -c 'import packaging'
OPENSILLICON_SYSTEM_C_HEADERS=1 python3 "$root/src/tools/builders/meson_cross.py" "$root" "${CC:-gcc}" "${CXX:-g++}" "$base" \
 "$root/src/build/libffi/stage/usr" "$root/src/build/pcre2/stage/usr" \
 "$root/src/build/glib/stage/usr" "$root/src/build/expat/stage/usr" "$root/src/build/x11/prefix"

PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
c_arguments=$(sed -n 's/^c_args = //p' "$base/cross.ini")
build_component 'LIB D-Bus configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dmessage_bus=true -Dtools=true -Dmodular_tests=disabled -Dinstalled_tests=false \
 -Dapparmor=disabled -Dselinux=disabled -Dlibaudit=disabled -Dsystemd=disabled \
 -Dlaunchd=disabled -Depoll=disabled -Dinotify=disabled -Dkqueue=disabled \
 -Ddoxygen_docs=disabled -Dducktype_docs=disabled -Dxml_docs=disabled -Dqt_help=disabled \
 -Dx11_autolaunch=disabled -Duser_session=false -Dsession_socket_dir=/tmp \
 --sysconfdir=/etc --localstatedir=/var -Druntime_dir=/run
build_component 'LIB D-Bus build' ninja -C "$build" -j4
build_component 'LIB D-Bus install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
touch "$base/.ready"
