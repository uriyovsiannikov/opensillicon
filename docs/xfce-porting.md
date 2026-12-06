# XFCE 4.20 porting plan and status

## Objective and constraints

Port the XFCE 4.20 desktop to OpenSillicon as a native X11 session. The finished
session must include `xfwm4`, `xfce4-panel`, `xfdesktop`, `xfce4-session`,
`xfce4-settings`, and Thunar, with mouse and keyboard interaction, launching
applications, persistent settings, and orderly logout. Keep the existing TinyX,
window manager, shell, filesystem, XMMS, and other applications working.

OpenSillicon is a BSD-like OS with its own kernel ABI and VFS. User programs and
libraries remain statically linked. Do not add ELF dynamic loading or shared
libraries to solve plugin/module discovery; make required modules built-in or
use supported out-of-process components. Keep Linux-only compatibility in the
musl adapter when upstream code actually needs it. Initially disable optional
compositing and Wayland paths, but do not omit required desktop behavior.

## Baseline audit (2026-12-06)

### Repository and build

- The repository has no root `AGENTS.md`; `src/tools/pkg/repo/_src/htop/upstream/AGENTS.md`
  applies only to that vendored subdirectory, not to the XFCE port.
- The current tree is `main` at `1e138266` (`Align ps columns using process
  snapshot widths`), tracking `origin/main`, and was clean before this document.
- `make -j2` succeeds immediately because the default kernel target is already
  up to date. Existing artifacts include `src/build/kernel.elf`, musl static
  libc archives and `src/build/opensillicon-live.iso`.
- `make musl-system-check` rebuilds the live ISO, then fails before reaching the
  shell. `system-check.py` hard-codes `-bios /usr/share/OVMF/OVMF_CODE.fd`, but
  this host only has `/usr/share/qemu/edk2-x86_64-code.fd`. The root Makefile
  already discovers `OVMF_CODE` and uses pflash. Fix the test launcher to use
  that same configuration, then rerun the baseline test before relying on it.
- Existing make targets provide `musl-check` and `musl-system-check`; there is
  no general unit-test target. Package integration lives in
  `src/user/pkg/Makefile`, with package recipes under
  `src/tools/pkg/repo/_src`.

### Existing relevant components

- The OS uses a vendored musl libc and a syscall translation layer in
  `src/user/thirdparty/musl/opensillicon/overlay/`. `__clone` explicitly
  returns `ENOSYS`; musl's normal pthread implementation also needs futex wait
  and wake operations. `set_tid_address` currently returns the process ID and
  is explicitly single-thread-only.
- Kernel `process` objects own address spaces, descriptor tables, signal state,
  and FS-base TLS. `fork` clones the address space; there is no user thread
  representation or shared-address-space thread creation yet. The kernel does
  have SMP scheduling and kernel threads, which are not substitutes for user
  threads. Thread exit, joinability, TLS, signals and fork/exec behavior must be
  designed with process lifetime and scheduler locking in mind.
- The VMM already tracks private and shared mappings and shared-memory mappings.
  The musl adapter accepts only anonymous private `mmap`; `munmap` and
  `mprotect` are routed to native calls. The VFS has a truncate vnode operation,
  but the syscall adapter has no rename or `ftruncate` path. `readlink` is not
  implemented. These are candidates for the real GLib/GIO and Thunar needs;
  implement only interfaces demonstrated to be required.
- Native `socketpair` exists. The musl network adapter handles stream
  `sendmsg`/`recvmsg` as vectored I/O but rejects ancillary data, so
  `SCM_RIGHTS` is absent. UNIX credential and D-Bus auth behavior need runtime
  checks. `poll`/`select` exist; epoll and inotify do not currently have native
  syscall routes.
- ELF loading accepts static `ET_EXEC` images and rejects `PT_INTERP` and
  `PT_DYNAMIC`. This matches the required static-only model. GTK/GDK and plugin
  registries must be configured or patched for static registration, not
  delegated to `dlopen`.
- The descriptor table capacity is 32. User init starts services with a null
  environment; the current shell sets only `TERM`. The shell is a small command
  interpreter, not a POSIX scripting shell. XFCE startup therefore needs a
  native launcher or targeted shell/session support plus explicit XDG and D-Bus
  environment setup.
- Existing X11 is TinyX/KDrive with `twm`, `xterm`, `feh`, Xlib, XCB and several
  X11 libraries. Xlib and XCB are deliberately built without thread support.
  TinyX registers SHAPE, BIG-REQUESTS, SYNC, XC-MISC, XFIXES, RENDER, RANDR and
  DAMAGE extensions. This is not yet evidence of the versions/behaviors GTK3 and
  XFCE need; probe the running server and verify keyboard/input extensions and
  clipboard/selection behavior. Start with compositing off.
- The existing XMMS tree vendors GLib 1.2.10 and GTK+ 1.2.10. There are no
  modern GLib 2.x, GTK3, Cairo, Pango, D-Bus or XFCE port recipes in the package
  repository. Keep the old XMMS stack isolated and working.

### Upstream version and dependency baseline

Target the 4.20.0 release tarballs for the core components. Upstream's 4.20
changelog states GLib/GObject/GIO/GDBus >= 2.72 and GdkPixbuf >= 2.42.8. Build
tooling and versions must be pinned in recipes, not fetched at floating
revisions. GTK3 is the X11 widget toolkit for this target. The working build
graph is expected to be:

```text
PCRE2 + libffi + zlib
  -> GLib 2.72+ (GObject, GIO, GModule, GThread; static built-in GIO modules)
  -> D-Bus daemon/client (session bus; no systemd)

FreeType + Fontconfig + HarfBuzz + Pixman + image codecs
  -> Cairo + Pango + GdkPixbuf >= 2.42.8 + ATK
  -> GTK 3.24.x (X11 backend; static GDK loaders and input modules)

existing X11 client ABI (extended after server probes)
  -> Xlib/XCB with correct thread support
  -> libxfce4util -> xfconf -> libxfce4ui / libxfce4windowing / exo / garcon
  -> xfwm4 + xfce4-panel + xfce4-settings + xfce4-session + xfdesktop + Thunar
```

This is a tiered dependency graph, not a substitute for checking each 4.20.0
tarball's configure/Meson metadata and runtime requirements. Optional components
such as power management and removable-volume management are out of the first
core session until their device/bus services exist. Preserve core desktop
behavior and document optional omissions. Panel plugins must be statically
registered or use a supported separate-process interface.

Authoritative upstream references:

- [Xfce 4.20 release announcement and component versions](https://mail.xfce.org/pipermail/xfce-announce/2024-December/001481.html)
- [Xfce 4.20 dependency changes](https://www.xfce.org/download/changelogs/4.20/)
- [Xfce build documentation](https://docs.xfce.org/xfce/building)
- [GLib threading model](https://docs.gtk.org/glib/threads.html)
- [D-Bus protocol and UNIX FD negotiation](https://dbus.freedesktop.org/doc/dbus-specification.html)

## Milestones, dependencies, and acceptance checks

Every milestone stays open until its acceptance checks have passed in the guest;
cross-compilation alone is not sufficient.

| # | Milestone and dependencies | Concrete acceptance evidence |
|---|---|---|
| 1 | Baseline OS; no dependencies | Clean `make`, bootable live ISO, system-check commands, graphical TinyX smoke test; record failures before changes. |
| 2 | Initial audit and plan | Tracked plan covers source architecture, package builder, exact pinned component versions, source-verified dependency graph, tests, blockers and status. Finish per-component upstream metadata audit before claiming complete. |
| 3 | User threads and TLS; prerequisite for modern GLib | Two or more user threads share writable memory/descriptors, have separate stacks/TLS and IDs, run on SMP, and one thread exits without killing its process. Stress create/exit/reuse and prove no leaks/UAF/deadlock. |
| 4 | pthread and synchronization; depends on 3 | In-guest create/join/detach/exit, TLS, mutex/condition/rwlock/once/TSD behave correctly under stress; no busy-spin waits or lost wakeups. |
| 5 | Required syscall/VFS/memory semantics; partly parallel with 3-4 | Tests cover interfaces selected from upstream traces, including mappings, protection/unmap, atomic rename, truncate, temp files, symlinks, signals, clocks, UNIX sockets, credentials and fd passing where required. Existing fork/exec/filesystem tests stay green. |
| 6 | Static GLib; depends on 4-5 | Reproducible target-only PCRE2/libffi/GLib archives; allocator, locale, main-loop and synchronization checks pass in guest without `dlopen` or host contamination. |
| 7 | GObject and GIO; depends on 6 | Type/object/refcount tests and GIO file, async, URI, module-registration and main-context tests pass in guest; required GIO backends are statically registered. |
| 8 | D-Bus; depends on 4, 5 and 7 | Per-user session bus passes auth, method, signal, name ownership, activation and clean-exit tests; UNIX FD negotiation behaves according to actual transport support, without systemd. |
| 9 | Static graphics stack; depends on 6-7 | Pixman, codecs, FreeType, Fontconfig, HarfBuzz, Cairo, Pango, GdkPixbuf and ATK statically built from target-only inputs; guest renders fonts/images; XMMS stack remains isolated. |
| 10 | GTK3 on X11; depends on 5, 7, 9 | GTK3 test app creates/closes/resizes a window, renders text/images, handles mouse/keyboard/focus, clipboard and dialogs/menus, and exits under `twm`. |
| 11 | Base XFCE libraries; depends on 8-10 | `libxfce4util`, `libxfce4ui`, `libxfce4windowing`, exo and garcon build statically and their small guest tools/tests run. |
| 12 | xfconf; depends on 8 and 11 | D-Bus property round-trip and configuration persistence across guest reboot pass. |
| 13 | xfwm4; depends on 10-12 | Runs under TinyX; focus, move/resize, keyboard shortcuts, workspace switching and restart/logout work with compositor disabled. |
| 14 | xfce4-panel; depends on 11-13 | Panel, task list, application menu, clock and workspace controls operate; required plugins resolve statically. |
| 15 | xfce4-settings and xfce4-session; depends on 8, 11-14 | Settings dialogs launch; appearance/input/window values persist; session starts/stops services and honors logout. |
| 16 | xfdesktop and Thunar; depends on 7-11 | Desktop background/icons and file manager work; browse, create, rename, copy, delete files and launch `.desktop` entries. |
| 17 | Full XFCE session; depends on 12-16 | Normal OpenSillicon startup exports HOME/PATH/DISPLAY/XDG/DBus environment, launches the complete session and shuts down children in order. Existing `startx`/twm remains selectable. |
| 18 | Functional/regression checks; depends on all above | Repeat guest interaction and reboot persistence; run OS checks, existing X11/XMMS tests and desktop checks; no tracked temporary artifacts or regressions. |
| 19 | Build integration and documentation; continuous, final audit at end | Reproducible package/ISO build, files installed at correct paths, each logical change in a verified local commit, no remote push without explicit permission, docs match observed support/limitations. |

## Implementation sequence

1. Make the existing boot/system-check harness use the Makefile's discovered
   `OVMF_CODE` through pflash and establish a passing pre-port guest baseline.
2. Design a process/thread ownership model before editing kernel structures.
   Prefer one process object with schedulable execution contexts and a shared
   address-space reference/lifetime, preserving independent fork semantics.
   Audit per-process signal timers, FS-base switching, syscall frames, wait,
   exit/reap, descriptor lifetime and SMP locking. Write focused kernel/user
   tests for thread scheduling and memory visibility before enabling musl.
3. Implement kernel wait/wake semantics for a user synchronization word using
   the existing scheduler wait channels, with atomic compare-and-block,
   interruption/timeout rules and SMP-safe wakeups. Expose a native BSD-like
   operation where suitable and map musl's required futex operations in the
   adapter. Add tests for contention, wake races, timeout and process death.
4. Implement musl's x86_64 clone/TLS/exit contract and pthread resource
   lifecycle; run the lifecycle and synchronization stress suite inside QEMU.
5. From upstream source and syscall tracing, add only required VFS, memory,
   signal, clock, socket and environment semantics. Address FD capacity based
   on runtime inventory, not an arbitrary global increase.
6. Add reproducible static recipes in dependency order. For every dependency,
   pin source URL/version/checksum, cross-build with target sysroot only,
   install into an isolated prefix, and add an in-guest smoke test. Resolve
   `dlopen`/GIO/GdkPixbuf/GDK modules through built-in registration.
7. Test GDBus and the session bus independently. Add Unix `SCM_RIGHTS` only if
   actual GIO/XFCE behavior needs it, with descriptor validation and ownership
   rules tested end-to-end.
8. Probe and then extend TinyX/Xlib/XCB. Port GTK3 only after its full X11
   rendering and input path is supported. First demonstrate a GTK3 window under
   `twm`; do not begin the desktop manager ports before that gate.
9. Port the XFCE 4.20.0 core in dependency order. Register mandatory panel,
   GIO and GDK modules statically. Use a native session launcher where the
   existing shell cannot correctly run upstream scripts.
10. Integrate boot/login and persistent home/config directories, then perform
    guest interaction, reboot persistence, session teardown, and regression
    tests. Keep each verified subsystem in its own local commit.

## Current status

- Milestone 1: baseline command-line check now passes. `make -j2` passed as an
  up-to-date build. The first `make musl-system-check` run confirmed the
  hard-coded firmware path prevented boot. After changing the runner to use
  the exported `OVMF_CODE` as a read-only pflash image, it booted the live ISO
  and all scripted shell, filesystem, networking, package, process-list and
  syscall checks passed (92 seconds). A current graphical TinyX smoke test is
  still outstanding.
- Milestone 2: initial plan drafted; source inspection of every XFCE 4.20.0
  component, exact dependency constraints, checksums and runtime requirements
  is still incomplete.
- Milestones 3-19: not complete.
- First implementation action completed: system-check now shares firmware
  discovery with the Makefile and boots using pflash. Next: capture a current
  graphical baseline, then design the kernel thread model from actual
  process/VMM/scheduler ownership paths.
