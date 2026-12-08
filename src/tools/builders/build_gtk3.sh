#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
. "$root/src/tools/builders/build_helpers.sh"

version=3.24.43
sha256=7e04f0648515034b806b74ae5d774d87cffb1a2a96c468cb5be476d51bf2f3c7
base="$root/src/build/gtk3"
archive="$base/download/gtk+-$version.tar.xz"
source="$base/source"
build="$base/build"
url="https://download.gnome.org/sources/gtk+/3.24/gtk+-$version.tar.xz"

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

patch_file="$root/src/tools/builders/patches/gtk3-static-builder-cursor.patch"
if patch -d "$source" -p1 --dry-run < "$patch_file" >/dev/null 2>&1; then
	patch -d "$source" -p1 < "$patch_file"
else
	patch -d "$source" -R -p1 --dry-run < "$patch_file" >/dev/null
fi

# Loadable print backends cannot be used by a static-only process. Core GTK
# still builds its printing API; printer/PDF backends are not yet integrated.
python3 - "$source/modules/meson.build" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1])
p.write_text("""gio_module_dirs = []
subdir('input')
print_backends = []
disabled_print_backends = ['cups', 'file', 'lpr', 'papi', 'test']
if get_option('default_library') != 'static'
  subdir('printbackends')
else
  cdata.set_quoted('GTK_PRINT_BACKENDS', '')
endif
""")
PYBUILD

# Use the version-matched, host-runnable Python generator. A newer system
# gdbus-codegen emits API guards absent from the target GLib 2.80 headers.
python3 - "$source/meson.build" "$root/src/build/glib/stage/usr/bin/gdbus-codegen" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]); s=p.read_text()
s='\n'.join(line for line in s.splitlines() if not line.startswith("meson.override_find_program('gdbus-codegen'"))+'\n'
override="meson.override_find_program('gdbus-codegen', find_program('"+sys.argv[2]+"', native: true), native: true)\n"
s=s.replace('glib_major_req = 2', override+'glib_major_req = 2', 1)
p.write_text(s)
PYBUILD

# Static GModule cannot open the executable as a module. Handle that
# failed self-open before querying symbols for GTK2/GTK3 dependency mixing.
python3 - "$source/gtk/gtkmodules.c" <<'PYBUILD'
import sys
from pathlib import Path
p=Path(sys.argv[1]); s=p.read_text()
old='  if (g_module_symbol (module, "gtk_progress_get_type", &func))'
new='  if (module == NULL)\n    return FALSE;\n\n'+old
if new not in s:
 s=s.replace(old,new,1)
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
 "$root/src/build/glib/stage/usr" "$root/src/build/expat/stage/usr" \
 "$root/src/build/fontconfig/stage/usr" "$root/src/build/pixman/stage/usr" \
 "$root/src/build/x11/prefix" "$root/src/build/xrender/stage/usr" "$root/src/build/xrandr/stage/usr" \
 "$root/src/build/harfbuzz/stage/usr" "$root/src/build/fribidi/stage/usr" "$root/src/build/cairo/stage/usr" "$root/src/build/pango/stage/usr" \
 "$root/src/build/gdk-pixbuf/stage/usr" "$root/src/build/atk/stage/usr" \
 "$root/src/build/libepoxy/stage/usr" "$root/src/build/dbus/stage/usr" \
 "$root/src/build/at-spi2-core/stage/usr" "$root/src/build/at-spi2-atk/stage/usr"

# Do not export the old XCB private stub-header path to GTK consumers.
sed -i 's/^Cflags:.*/Cflags:/' "$base/pkgconfig/pthread-stubs.pc"

PKG_CONFIG_PATH=
PKG_CONFIG_LIBDIR="$base/pkgconfig"
PKG_CONFIG_SYSROOT_DIR=
# Cross dependency lookup is isolated by cross.ini. Host resource generators
# must resolve through the host's own pkg-config metadata and executable path.
unset PKG_CONFIG_PATH PKG_CONFIG_LIBDIR PKG_CONFIG_SYSROOT_DIR
# GTK also spells some Cairo headers as <cairo/...>.
c_arguments=$(python3 - "$base/cross.ini" "$root/src/build/cairo/stage/usr/include" <<'PYFLAGS'
import ast,sys
from pathlib import Path
line=next(x for x in Path(sys.argv[1]).read_text().splitlines() if x.startswith('c_args = '))
print(repr(ast.literal_eval(line.split(' = ',1)[1])+['-I'+sys.argv[2]]))
PYFLAGS
)
build_component 'LIB GTK3 configure' meson setup --reconfigure --clearcache "$build" "$source" \
 --cross-file "$base/cross.ini" "-Dc_args=$c_arguments" --prefix=/usr --libdir=lib \
 --default-library=static -Dprefer_static=true --wrap-mode=nodownload \
 -Dx11_backend=true -Dwayland_backend=false -Dbroadway_backend=false \
 -Dwin32_backend=false -Dquartz_backend=false -Dxinerama=no \
 -Dcloudproviders=false -Dprofiler=false -Dtracker3=false -Dcolord=no \
 -Dprint_backends= -Dgtk_doc=false -Dman=false -Dintrospection=false \
 -Ddemos=false -Dexamples=false -Dtests=false -Dinstalled_tests=false \
 -Dbuiltin_immodules=all
build_component 'LIB GTK3 build' ninja -C "$build" -j4
build_component 'LIB GTK3 install' meson install -C "$build" --no-rebuild --destdir "$base/stage"
# Make the installed GTK metadata available to static application checks.
python3 - "$base" <<'PYBUILD'
import sys
from pathlib import Path
base=Path(sys.argv[1]); prefix=base/'stage/usr'
for src in (prefix/'lib/pkgconfig').glob('*.pc'):
 (base/'pkgconfig'/src.name).write_text(src.read_text().replace('prefix=/usr', 'prefix='+str(prefix)))
PYBUILD
touch "$base/.ready"
