#!/usr/bin/env python3
"""Package native XFCE session components for the combined guest check."""
from pathlib import Path
import shutil
import subprocess
root = Path(__file__).resolve().parents[3]
build = root / 'src/build'
repo = root / 'src/tools/pkg/repo/_pkges'
components = {
 'xfce-session': ('xfce4-session', ['xfce4-session'], []),
 'xfsettingsd': ('xfce4-settings', ['xfsettingsd', 'xfce4-settings-manager'], ['xfce4']),
 'xfdesktop': ('xfdesktop', ['xfdesktop'], ['backgrounds', 'pixmaps']),
 'thunar': ('thunar', ['Thunar'], ['Thunar', 'applications', 'dbus-1']),
}
for name, (directory, binaries, assets) in components.items():
 source = build / directory / 'stage/usr'
 stage = build / directory / 'session-smoke-stage'
 shutil.rmtree(stage, ignore_errors=True)
 (stage / 'usr/bin').mkdir(parents=True)
 for binary in binaries:
  target = stage / 'usr/bin' / binary
  shutil.copy2(source / 'bin' / binary, target)
  subprocess.run(['strip', '--strip-debug', str(target)], check=True)
 for asset in assets:
  if (source / 'share' / asset).exists():
   shutil.copytree(source / 'share' / asset, stage / 'usr/share' / asset, symlinks=True)
 if (source / 'etc/xdg').exists():
  shutil.copytree(source / 'etc/xdg', stage / 'usr/etc/xdg', symlinks=True)
 if name == 'xfdesktop':
  shutil.copy2(build / 'xfdesktop/xfdesktop-render-check.elf', stage / 'usr/bin/xfdesktop-render-check')
 if name == 'xfce-session':
  shutil.copy2(build / 'iceauth/iceauth', stage / 'usr/bin/iceauth')
  # The upstream defaults start all five genuine XFCE clients.
  shutil.copytree(source / 'share/xdg-desktop-portal', stage / 'usr/share/xdg-desktop-portal')
 license_dir = stage / 'usr/share' / (name + '-smoke')
 license_dir.mkdir(parents=True, exist_ok=True)
 shutil.copy2(build / directory / 'source/COPYING', license_dir / 'COPYING')
 subprocess.run([str(build / 'pkg/pkg-build'), name + '-smoke', '4.20.0', str(stage),
                 str(repo / (name + '-smoke-4.20.0.spkg')), 'Native XFCE session guest check component'], check=True)
