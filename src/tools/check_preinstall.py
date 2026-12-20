"""Destructive installer tests confined to sparse, synthetic NVMe images."""
import errno
import hashlib
import os
from pathlib import Path
import sys
import tempfile

from check_dual import ROOT_TYPE, boot, run

# 1 TB, 512-byte sectors. Reproduce the original layout and a possible
# prepared layout without opening a host disk or copying any host data.
SECTORS = 2000409264
LINUX = "4f68bce3-e8cd-4db1-96e7-fbcaf984b709"
ESP = 1865134080
ROOT = ESP + 512 * 2048
END = ROOT + 64 * 1024 * 2048


def fingerprint(disk, skip_targets=False):
    """Include offsets and bytes of all allocated extents outside the targets."""
    digest = hashlib.sha256()
    size = disk.stat().st_size
    digest.update(size.to_bytes(8, "little"))
    ranges = [(0, ESP * 512), (END * 512, size)] if skip_targets else [(0, size)]
    with disk.open("rb", buffering=0) as f:
        for start, end in ranges:
            while start < end:
                try:
                    pos = f.seek(start, os.SEEK_DATA)
                except OSError as exc:
                    if exc.errno == errno.ENXIO:
                        break
                    raise
                if pos >= end:
                    break
                start = min(f.seek(pos, os.SEEK_HOLE), end)
                digest.update(pos.to_bytes(8, "little"))
                f.seek(pos)
                while f.tell() < start:
                    chunk = f.read(min(start - f.tell(), 1024 * 1024))
                    if not chunk:
                        raise RuntimeError("short disk read")
                    digest.update(chunk)
    return digest.digest()


def check(work, scenario, args):
    disk = work / "test.img"
    with disk.open("xb") as f:
        f.truncate(SECTORS * 512)
    layout = "label: gpt\nstart=2048,size=1GiB,type=U\n"
    if scenario == "original":
        layout += f"start=2099200,size=1998307328,type={LINUX}\n"
    else:
        layout += f"start=2099200,size={ESP-2099200},type={LINUX}\n"
        layout += f"start={ESP},size=512MiB,type=U\n"
        layout += f"start={ROOT},size=64GiB,type={ROOT_TYPE}\n"
        if scenario == "ambiguous":
            layout += "size=2MiB,type=U\n"
    run("sfdisk", disk, input=layout.encode())
    if scenario == "attributes":
        run("sfdisk", "--part-attrs", disk, "4", "60")
    with disk.open("r+b") as f:
        f.seek(2048 * 512)
        f.write(b"existing ESP")
        f.seek(2099200 * 512 + 65536)
        f.write(b"Linux data")
        if scenario == "occupied":
            f.seek(ROOT * 512 + 65536)
            f.write(b"occupied")
    mode = scenario if scenario in ("install", "cancel", "changed") else "reject"
    before = fingerprint(disk, mode == "install")

    # OVMF can repair damaged GPT headers automatically. Inject the fault
    # after firmware handoff, while scinstall is waiting for disk selection.
    def inject():
        nonlocal before
        with disk.open("r+b") as f:
            f.seek(512 if scenario == "primary" else (SECTORS - 1) * 512)
            f.write(b"BAD GPT!")
            f.flush()
            os.fsync(f.fileno())
        before = fingerprint(disk)

    boot(disk, work, *args, mode=mode,
         before_select=inject if scenario in ("primary", "backup") else None,
         before_confirm=inject if scenario == "changed" else None)
    if mode == "install":
        boot(disk, work, *args, mode="installed")
    if before != fingerprint(disk, mode == "install"):
        raise RuntimeError(f"unexpected writes during {scenario}")
    print(f"{scenario} passed ({mode})", flush=True)


if __name__ == "__main__":
    for case in ("original", "primary", "backup", "attributes", "ambiguous",
                 "occupied", "cancel", "changed", "install"):
        with tempfile.TemporaryDirectory() as directory:
            check(Path(directory), case, sys.argv[1:])
