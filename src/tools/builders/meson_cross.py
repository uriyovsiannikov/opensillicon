#!/usr/bin/env python3
"""Generate isolated OpenSillicon Meson compiler and dependency metadata."""
import sys, subprocess, os
from pathlib import Path
root=Path(sys.argv[1]); base=Path(sys.argv[4])
(base/'pkgconfig').mkdir(exist_ok=True)
for directory in sys.argv[5:]:
 directory=Path(directory)
 for src in list((directory/'lib/pkgconfig').glob('*.pc')) + list((directory/'share/pkgconfig').glob('*.pc')):
  (base/'pkgconfig'/src.name).write_text(src.read_text().replace('prefix=/usr',f'prefix={directory}').replace('${pcfiledir}', str(src.parent)))
(base/'pkgconfig/zlib.pc').write_text(f"""Name: zlib
Description: OpenSillicon static zlib
Version: 1.3.2
Libs: -L{root}/src/build/libz -lz
Cflags: -I{root}/src/tools/pkg/repo/_src/twm/deps/libz
""")
inc=subprocess.check_output([sys.argv[2],'-print-file-name=include'],text=True).strip()
cargs=['-U__linux__','-Ulinux','-U__gnu_linux__','-DOPEN_SILLICON','-nostdinc','-I'+inc,'-I'+str(root/'src/build/musl/sysroot/include'),'-O2','-fno-pie','-mno-red-zone','-fno-stack-protector']
if os.environ.get('OPENSILLICON_SYSTEM_C_HEADERS') == '1':
 target_headers = str(root/'src/build/musl/sysroot/include')
 cargs = ['-isystem' + target_headers if arg == '-I' + target_headers else arg for arg in cargs]
cppargs = list(cargs)
if os.environ.get('OPENSILLICON_CXX_HEADERS') == '1':
 # Only compiler C++ SDK headers; never its host C/fortify include paths.
 probe = subprocess.run([sys.argv[3], '-E', '-x', 'c++', '-v', '/dev/null'],
                        capture_output=True, text=True, check=True)
 directories = [line.strip() for line in probe.stderr.splitlines()
                if line.startswith(' ') and '/c++/' in line]
 if not directories:
  raise SystemExit('C++ compiler SDK headers not found')
 # Meson drops -isystem paths it recognizes as compiler defaults, even
 # with -nostdinc. Explicit -I paths must precede target C headers so the
 # C++ SDK's include_next wrappers reach those target headers.
 target_headers = str(root/'src/build/musl/sysroot/include')
 cppargs = ['-I' + directory for directory in directories] + [
  arg for arg in cppargs if arg != '-I' + target_headers
 ] + ['-isystem' + target_headers]
link=['-nostdlib','-static','-no-pie','-L'+str(root/'src/build/musl/sysroot/lib'),'-Wl,-T,'+str(root/'src/user/c_linker.ld'),str(root/'src/build/musl/sysroot/lib/crt1.o'),'-Wl,--start-group',str(root/'src/build/musl/sysroot/lib/libc.a'),'-lgcc','-Wl,--end-group']
(base/'cross.ini').write_text(f"""[binaries]
c = '{sys.argv[2]}'
cpp = '{sys.argv[3]}'
ar = 'ar'
strip = 'strip'
pkg-config = ['pkg-config', '--static']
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
cpp_args = {cppargs!r}
c_link_args = {link!r}
cpp_link_args = {link!r}
""")
