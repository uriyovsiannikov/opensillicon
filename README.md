<div align="center">
  <img src="other/logo.png" alt="logo" width="88">
  <h1>opensillicon</h1>
  <p>a small x86_64 operating system built from the ground up.</p>
  <img src="other/screenshot2.png" alt="shell" width="620">
</div>

opensillicon is an experimental unix-like operating system with a modular
monolithic kernel and a native userspace.

## architecture

```
hardware - uefi - smp - pci - disk - nic - hda - gpu - usb
    |
    v
+----------------------------------------------------------------+
| kernel                                                         |
| boot/mm/sched / process/ipc / vfs / ctcp / drivers             |
+----------------------------------------------------------------+
    | syscalls - sysctl - /dev
    v
+----------------------------------------------------------------+
| userspace                                                      |
| init/svctl / sh / coreutils / pkg                              |
+----------------------------------------------------------------+
```

## build and run

on a linux x86_64 host, install gcc, gnu binutils, gnu make, py3, qemu-x86 and `xorriso`, then run:

```sh
make
make root      # build the root filesystem
make run-gui   # graphical display
```

## NVMe storage

The x86_64 kernel probes PCIe NVMe controllers at boot. It exposes namespace
1 on up to four controllers as `/dev/nvme0n1` through `/dev/nvme3n1`.
GPT partitions use names such as `/dev/nvme0n1p2`. The current driver
supports 512-byte and 4096-byte logical sectors without metadata, polls
one command at a time and transfers up to 4 KiB per command. Pass
`nvme=off` on the kernel command line to skip this probe.

Run `make nvme-check` with QEMU and OVMF installed to boot temporary
copies of the root image at both sector sizes. The test checks for init
on the serial console and a persisted boot log on each virtual disk.

Build the Live USB image with `make live-iso`. Choose OpenSillicon Live
to inspect `/tmp/btlog.log` and `blkconf -l`. The whole-disk installer replaces
all partitions. For a disk shared
with another OS, use the [prepared dual boot mode](src/user/scinstall/DUAL_BOOT.md).
Back up the disk before changing partitions.

## source map

- `src/kernel/` - kernel, architecture code, drivers, filesystems, and networking.
- `src/user/` - init, shell, utilities, musl under `thirdparty/musl/`, and xorg components.
- `src/include/` - kernel and userspace abi headers.
- `src/tools/` - image and filesystem build tools.
- `src/build/` - generated build artifacts.

## license

project code is available under the [bsd 2-clause license](LICENSE). vendored
and third-party components retain their respective licenses.
