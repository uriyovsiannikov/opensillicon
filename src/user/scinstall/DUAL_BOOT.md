# Installing next to Linux on GPT

Back up the disk and verify that the backup can be restored. Keep a Linux
recovery USB available. The installer cannot shrink Btrfs, move partitions
or recover files. Free space reported inside Linux is still part of the
Linux filesystem. Use Linux tools to prepare unallocated space first.
Follow the [Btrfs resize instructions](https://btrfs.readthedocs.io/en/latest/btrfs-filesystem.html)
and shrink the filesystem before reducing its partition. Preserve the start
sector of every existing partition.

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

The installer requires exactly one writable candidate of each type on the
same disk and checks that the first 68 KiB of each candidate are zero.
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
