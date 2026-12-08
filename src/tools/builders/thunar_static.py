#!/usr/bin/env python3
"""Give released Thunar extensions distinct native static entry points."""
from pathlib import Path
import sys
source, build = map(Path, sys.argv[1:])
root = source.parents[3]
names = ('apr', 'sbr', 'uca', 'wallpaper')
header = ['/* Static upstream Thunar extensions. */', '#include <gio/gio.h>', 'GResource *thunar_uca_get_resource (void);']
for name in names:
 header += [f'void os_thunar_{name}_initialize (ThunarxProviderPlugin *);',
            f'void os_thunar_{name}_shutdown (void);',
            f'void os_thunar_{name}_list_types (const GType **, gint *);',
            f'static void os_thunar_{name}_module_initialize (ThunarxProviderModule *module)',
            '{', f'  os_thunar_{name}_initialize (THUNARX_PROVIDER_PLUGIN (module));', '}']
header += ['static gboolean os_thunar_static_load (ThunarxProviderModule *module, const gchar *name)', '{']
for name in names:
 header += [f'  if (g_strcmp0 (name, "thunar-{name}") == 0)', '    {',
            ('      thunar_uca_get_resource ();' if name == 'uca' else '      /* Static extension entry points. */'),
            f'      module->initialize = os_thunar_{name}_module_initialize;',
            f'      module->shutdown = os_thunar_{name}_shutdown;',
            f'      module->list_types = os_thunar_{name}_list_types;',
            '      module->initialize (module);', '      return TRUE;', '    }']
header += ['  return FALSE;', '}']
(build / 'thunarx/thunar-static-extensions.h').write_text('\n'.join(header) + '\n')
for name in names:
 with (build / f'plugins/thunar-{name}/Makefile').open('a') as f:
  f.write('\nAM_CPPFLAGS += ' + ' '.join(f'-Dthunar_extension_{func}=os_thunar_{name}_{func}' for func in ('initialize','shutdown','list_types')) + '\n')
p=build / 'Makefile'
lines=p.read_text().splitlines(True)
plugin=next(line for line in lines if line.lstrip().startswith('plugins '))
lines.remove(plugin)
i=next(i for i,line in enumerate(lines) if line.lstrip().startswith('thunar\t'))
lines.insert(i, plugin)
p.write_text(''.join(lines))
archives=' '.join(f'$(top_builddir)/plugins/thunar-{name}/.libs/libthunar-{name}{"-plugin" if name=="wallpaper" else ""}.a' for name in names)
p = build / 'thunar/Makefile'
p.write_text(p.read_text().replace('$(top_builddir)/thunarx/libthunarx-$(THUNARX_VERSION_API).la', '$(top_builddir)/thunarx/.libs/libthunarx-3.a'))
with (build / 'thunar/Makefile').open('a') as f:
 f.write('\nthunar_LINK = $(CC) $(thunar_CFLAGS) $(CFLAGS) $(LDFLAGS) -o $@\n')
 f.write('\nthunar_DEPENDENCIES += ' + str(root / 'src/build/x11/prefix/lib/libICE.a') + ' ' + str(root / 'src/build/musl/sysroot/lib/libc.a') + ' ' + archives + '\n')
 f.write('\nthunar_LDADD += -Wl,--start-group ' + archives + ' $(top_builddir)/thunarx/.libs/libthunarx-3.a -Wl,--end-group\n')
