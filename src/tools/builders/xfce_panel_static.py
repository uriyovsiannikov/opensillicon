#!/usr/bin/env python3
"""Wire XFCE's released plugins into the static native panel build."""
from pathlib import Path
import sys
source, build = map(Path, sys.argv[1:])
root = source.parents[3]
plugins = 'actions applicationsmenu clock directorymenu launcher pager separator showdesktop systray tasklist windowmenu'.split()
header = ['/* Native static plugin registry: actual upstream plugin implementations. */']
for name in plugins:
    header.append(f'GType os_panel_{name}_init (GTypeModule *, gboolean *);')
header += ['static PluginInitFunc', 'os_panel_static_lookup (const gchar *name)', '{']
for name in plugins:
    header.append(f'  if (g_strcmp0 (name, "{name}") == 0) return os_panel_{name}_init;')
header += ['  return NULL;', '}']
(build / 'panel/panel-static-plugins.h').write_text('\n'.join(header) + '\n')
# Each archive exports its own name instead of the shared module entry symbol.
for name in plugins:
    p = build / f'plugins/{name}/Makefile'
    with p.open('a') as f:
        f.write(f'\nAM_CPPFLAGS += -Dxfce_panel_module_init=os_panel_{name}_init\n')
# Build archives before linking the executable, then rescan mutually dependent
# plugin, common and panel archives within one static group.
p = build / 'Makefile'
s = p.read_text().replace('\tpanel \\\n\tplugins \\', '\tplugins \\\n\tpanel \\')
p.write_text(s)
p = build / 'panel/Makefile'
archives = ' '.join(f'$(top_builddir)/plugins/{name}/.libs/lib{name}.a' for name in plugins)
s = p.read_text().replace('$(top_builddir)/libxfce4panel/libxfce4panel-$(LIBXFCE4PANEL_VERSION_API).la', '$(top_builddir)/libxfce4panel/.libs/libxfce4panel-2.0.a').replace('$(top_builddir)/common/libpanel-common.la', '$(top_builddir)/common/.libs/libpanel-common.a')
p.write_text(s)
with p.open('a') as f:
    f.write('\nxfce4_panel_LINK = $(CC) $(xfce4_panel_CFLAGS) $(CFLAGS) $(LDFLAGS) -o $@\n')
    f.write('\nxfce4_panel_DEPENDENCIES += ' + str(root / 'src/build/libwnck/stage/usr/lib/libwnck-3.a') + ' ' + str(root / 'src/build/x11/prefix/lib/libICE.a') + ' ' + str(root / 'src/build/musl/sysroot/lib/libc.a') + ' ' + archives + '\n')
    f.write('\nxfce4_panel_LDADD += -Wl,--start-group ' + archives + ' $(top_builddir)/common/.libs/libpanel-common.a $(top_builddir)/libxfce4panel/.libs/libxfce4panel-2.0.a -Wl,--end-group\n')
