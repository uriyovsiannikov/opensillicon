# Installing next to Linux on GPT

Back up the disk and verify that the backup can be restored. Keep a Linux
recovery USB available. The installer cannot shrink Btrfs, move partitions
or recover files. Free space reported inside Linux is still part of the
Linux filesystem. Use Linux tools to prepare unallocated space first.
Follow the [Btrfs resize instructions](https://btrfs.readthedocs.io/en/latest/btrfs-filesystem.html)
and shrink the filesystem before reducing its partition. Preserve the start
sector of every existing partition.

## Check the laptop before changing the layout

Record the current layout and boot entries from Linux and save them
with the backup. These commands only inspect the example device.

```sh
lsblk -b -o NAME,MODEL,SIZE,START,LOG-SEC,FSTYPE,PARTTYPE,PARTUUID,MOUNTPOINTS
sudo sfdisk --verify /dev/nvme0n1
sudo smartctl -a /dev/nvme0n1
btrfs device stats /
bootctl status
```

Boot the Live USB using the one-time firmware menu. Check the keyboard,
display and detected disk model and capacity. On the original layout
with no prepared targets, the dual installer must refuse installation.
If a target is offered unexpectedly, press Esc and investigate. Reboot
into the original Linux system before making any partition changes.
Stop if there are storage errors or the backup has not been verified.

## Prepare two dedicated partitions

This example assumes Linux owns the first two partitions. The installer
uses GPT types, so partition numbers may differ. The type GUID is separate
from each partition's unique PARTUUID.

| Example | Purpose | Suggested size | GPT type |
| --- | --- | --- | --- |
| nvme0n1p1 | Existing Linux EFI | Unchanged | Leave unchanged |
| nvme0n1p2 | Existing Linux Btrfs | After manual resizing | Leave unchanged |
| nvme0n1p3 | New opensillicon EFI | 512 MiB | `c12a7328-f81f-11d2-ba4b-00a0c93ec93b` |
| nvme0n1p4 | New opensillicon root | 64 GiB | `53494c46-5300-4000-8000-4f50454e5349` |

Create the last two partitions only in unallocated space. Leave both
unformatted. Use a root size divisible by 4096 bytes. Check the disk,
partition numbers, types and mount points from Linux with
`lsblk -o NAME,SIZE,FSTYPE,PARTTYPE,PARTUUID,MOUNTPOINTS`.

The installer rereads GPT before selection and after confirmation.
Both GPT copies must be valid and agree. Leave GPT attribute bits clear
on the two new targets. The installer requires exactly one eligible
writable candidate of each type on the same disk and checks that the
first 68 KiB of each candidate are zero.
Old data in newly allocated space can cause a refusal. A zero prefix
does not guarantee an empty partition. Verify both targets independently.
The EFI formatter also requires a start LBA that fits in 32 bits.

## Install from Live USB

1. Build with `make live-iso` and boot `src/build/opensillicon-live.iso` in UEFI mode.
2. Select **OpenSillicon Dual Boot (prepared partitions)**. The separate
   **erase whole disk** entry destroys existing partitions.
3. Select the disk. Compare both proposed device names and sizes with the
   Linux layout. Cancel if either target contains data you need.
4. Type the displayed confirmation only after checking both targets. The
   installer formats those partitions, copies and verifies files and
   installs Limine on the dedicated EFI partition. It preserves the GPT.

From a root console on the Live RAM system, `scinstall --dual -N /dev/nvme0n1`
previews the plan. `scinstall --dual --text` runs the interactive text mode.

## Limine menu

During installation, scinstall reads the EFI directories on existing
FAT32 EFI partitions of the selected disk. The preview lists detected
paths and the number of additional entries. Each entry uses the original
partition's GPT PARTUUID and the discovered path with the
[Limine EFI protocol](https://github.com/Limine-Bootloader/Limine/blob/v12.9.6/CONFIG.md).
The label includes the first eight characters of the PARTUUID.

The scanner checks the x86-64 EFI application header. It prioritizes
images under `/EFI/Linux/` and unified kernel images (UKIs) identified by
a `.linux` section in the first 4 KiB of the file. It also recognizes
shim, GRUB, systemd-boot, Windows Boot Manager, rEFInd and Limine by
their usual x64 filenames. A shim takes precedence over GRUB in the
same directory. The scanner uses BOOTX64.EFI only if it finds no other
recognized loader on that partition.

The menu holds up to eight external entries. Paths may contain ASCII
letters, digits, spaces, dots, underscores, plus signs and hyphens, up to
191 bytes including separators. The scanner reads up to 4096 sectors per
partition and descends up to six directory levels including EFI.
OpenSillicon remains the default after ten seconds. When loaders are found,
Reboot and Shutdown follow them. Otherwise only OpenSillicon appears.

A directly launched UKI must supply its own initramfs and required kernel
arguments. Options from the original Linux boot menu will not be inherited.
Keep the original boot entry available and test both choices before
changing the firmware default. OpenSillicon updates preserve the menu.
If a Linux update renames or moves an image, adjust the corresponding
path in `/EFI/BOOT/limine.conf` on the new ESP.

## Boot selection

The installer leaves UEFI NVRAM and the Linux boot order alone. Use the
firmware's boot-from-file option for `\EFI\BOOT\BOOTX64.EFI` on the **new**
EFI partition. Automatic discovery of a second EFI partition varies by
firmware. Limine selects the root by PARTUUID.

If needed, create a separate entry from Linux after confirming the new ESP
is partition 3 on this exact device. Check existing entries first. The
following example uses [efibootmgr](https://man.archlinux.org/man/efibootmgr.8.en)
with create-only mode to preserve the default boot order.

```sh
sudo efibootmgr -v
sudo efibootmgr -C -d /dev/nvme0n1 -p 3 -L OpenSillicon -l '\EFI\BOOT\BOOTX64.EFI'
sudo efibootmgr -v
```

For one boot, use `sudo efibootmgr -n XXXX` with the four hexadecimal digits
of the newly created entry. Verify the partition GUID in the entry before
rebooting. No Linux bootloader configuration is modified by scinstall.

## Regression test

Run `make dual-check` with QEMU, matching OVMF code and variable templates,
Python 3, sfdisk, dosfstools, btrfs-progs and mtools. Set `OVMF_CODE` and
`OVMF_VARS` explicitly if autodetection fails. The test creates a private
NVMe image with a FAT32 EFI partition and Btrfs, installs to partitions
3 and 4, boots without the ISO and checks that a second installation is
refused. It compares all bytes outside the selected partitions by SHA-256.

To exercise multiple loaders, set `EFI_TEST_KERNEL` to a local x86-64 Linux
kernel image before running `make dual-check`. This variant uses GNU
objcopy and the systemd EFI stub (override its path with `ARCH_TEST_STUB`)
to build a temporary UKI in a vendor directory with a private initramfs.
It checks the menu order and duplicate filtering, verifies Linux reaches
the init process, then tests both firmware actions and OpenSillicon.
Only the Linux boot uses a temporary overlay because systemd-stub can
update its own ESP seed files. All writes by the installer, firmware
actions and OpenSillicon are included in the comparison.
Without that variable the test checks the single-entry fallback.


## Failure tests

Run `make preinstall-check` on a host filesystem that supports large
sparse files and SEEK_DATA/SEEK_HOLE. This uses synthetic 1 TB NVMe
images with 512-byte sectors. The test checks refusal on the original
two-partition layout, a damaged primary or backup GPT, special target
attributes, ambiguous EFI targets and a populated root header. It also
checks Escape cancellation, GPT changes after preview, and installation
and reboot with a 512 MiB ESP and 64 GiB root near the end of the disk.
The test compares allocated extents outside the permitted write range.
Firmware may repair GPT during boot, so the test injects broken headers
after firmware handoff.

`make format-errors-check` runs the host formatter tests separately.
They inject a failure at each I/O operation and check that each formatter
stops immediately. They do not simulate power loss or guarantee recovery.
`make nvme-check` tests root mounting and boot log persistence with
512-byte and 4096-byte logical sectors in QEMU.
