# OpenSillicon x86-64 runtime linker

Build the SDK with `make musl`. Build a program from the repository root with
`src/build/musl/sysroot/bin/musl-gcc hello.c -o hello`. Use `-no-pie` for
a dynamic ET_EXEC when linking legacy non-PIC archives. For a DSO use
`-shared -fPIC -Wl,-soname,libexample.so.1` and install the file under its
SONAME. The native package link flags live in `src/mk/dynamic.flags`.

The kernel validates PT_INTERP against `/libexec/ld-opensillicon.so.1` and
maps the executable and interpreter into a single new address space before
committing exec. PIE loads at 0x40000000 and the interpreter at 0x4000000000.
These fixed biases do not provide ASLR. AT_PHDR and AT_ENTRY describe the
main object. AT_BASE is the interpreter bias. Old static ET_EXEC files
retain AT_BASE zero. Init, /rescue/sh and storage recovery tools stay static.

The interpreter starts without libc or self relocations. It resolves
DT_NEEDED breadth first using /lib, /usr/lib and /usr/local/lib in order.
Only bare file names are accepted. Environment variables cannot change this
search. The build emits SysV and GNU hashes. The interpreter requires DT_HASH.
Relocations are eager and support RELATIVE, GLOB_DAT, JUMP_SLOT, 64 and
COPY. The interpreter protects DSO segments according to PT_LOAD and
GNU_RELRO after relocation.

## Shared executable pages

The ABI v32 interpreter requires a kernel with MAP_LIBRARY (135). Install
the kernel before updating the interpreter. Existing programs keep their
original PT_INTERP and libc SONAME. For each library, rtld passes an open
descriptor, a mapping span and a sorted list of file-backed executable ranges.
The kernel maps these pages RX directly, leaving anonymous space for the
remaining segments. Writable data, GOT, BSS and relocation targets are
private. This API is specific to the loader. It does not implement general
file-backed mmap or demand paging.

The kernel reads each range at explicit offsets and zeroes padding in edge
pages. It compares all bytes before reusing a frame for the same inode and
offset. This costs a file read per load but preserves old mappings across
updates and handles inode reuse. A fork retains each shared frame. Asking
for write access via mprotect first detaches a private copy. munmap, exec,
exit and failed loads drop references. The last reference frees the frame.

The 64-bit sysctls `vm.textpages` and `vm.textrefs` report unique cached
frames and total references, including pending loads. At steady state the
difference times `hw.pagesize` gives the physical bytes saved by sharing
text, excluding bookkeeping. The counts are system-wide and expose no
physical addresses.

Musl initializes the executable's TLS and environment before invoking the
registered constructors in dependency order. Destructors run in reverse.
The current limits are 48 objects including the executable and 32 program
headers per object. DSO TLS, lazy binding, dlopen/dlsym, symbol versions,
IFUNC and packed RELR relocations are outside this ABI.

* `make rtld-check` boots a disposable image and tests PIE, dynamic ET_EXEC,
  TLS, COPY, constructor order, a missing library, a missing interpreter
  and a real static recovery shell. It also checks the ELF-derived page
  count across fork and a second exec, private data and code changes,
  modified file contents, unmapping and final frame reclamation.
* `make musl-check` runs the libc probe both statically and dynamically.
* `make musl-system-check` drives the Live ISO through QEMU's console.
