"""Exercise the Live installer on a private GPT image with FAT32 and Btrfs."""
import hashlib
import json
import mmap
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

MIB = 1024 * 1024
ROOT_TYPE = "53494c46-5300-4000-8000-4f50454e5349"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, **kwargs).stdout


def fixture(work):
    disk = work / "dual.img"
    with disk.open("xb") as f:
        f.truncate(1024 * MIB)
    layout = f"""label: gpt
size=64MiB, type=U
size=160MiB, type=linux
size=128MiB, type=U
size=512MiB, type={ROOT_TYPE}
"""
    run("sfdisk", disk, input=layout.encode())
    parts = json.loads(run("sfdisk", "--json", disk))["partitiontable"]["partitions"]
    esp, linux = work / "efi.img", work / "linux.img"
    for path, part in zip((esp, linux), parts):
        with path.open("xb") as f:
            f.truncate(part["size"] * 512)
    run("mkfs.fat", "-F", "32", esp)
    marker = work / "linux.txt"
    marker.write_text("original EFI partition\n")
    run("mcopy", "-i", esp, marker, "::linux.txt")
    run("mkfs.btrfs", "-q", linux)
    with disk.open("r+b") as f:
        for path, part in zip((esp, linux), parts):
            f.seek(part["start"] * 512)
            with path.open("rb") as source:
                shutil.copyfileobj(source, f)
    return disk, parts


def protected_hash(disk, parts):
    # Cover both GPT copies, protective MBR, earlier partitions and all gaps.
    digest = hashlib.sha256()
    with disk.open("rb") as f:
        for part in parts[2:] + [{"start": disk.stat().st_size // 512, "size": 0}]:
            end = part["start"] * 512
            while f.tell() < end:
                chunk = f.read(min(MIB, end - f.tell()))
                if not chunk:
                    raise RuntimeError("truncated test disk")
                digest.update(chunk)
            f.seek(end + part["size"] * 512)
    return digest.digest()


def boot(disk, work, qemu, ovmf, iso, variables, mode):
    nvram = work / "vars.fd"
    shutil.copyfile(variables, nvram)
    log = work / mode
    command = [qemu, "-machine", "q35", "-accel", "tcg", "-cpu", "max", "-m", "1024M",
               "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf}",
               "-drive", f"if=pflash,format=raw,file={nvram}",
               "-drive", f"file={disk},if=none,id=d,format=raw",
               "-device", "nvme,drive=d,serial=DUALTEST", "-nic", "none",
               "-display", "none", "-serial", f"file:{log}", "-monitor", "stdio"]
    if mode != "installed":
        command.extend(["-cdrom", iso, "-boot", "order=d"])
    with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL) as vm:
        def wait_for(marker, timeout=60):
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline and vm.poll() is None:
                if log.exists() and marker in log.read_bytes():
                    return
                time.sleep(0.2)
            if log.exists():
                print(log.read_bytes()[-1200:])
            raise RuntimeError(f"did not reach {marker!r}")

        def key(name):
            vm.stdin.write(f"sendkey {name} 50\n".encode())
            vm.stdin.flush()
            time.sleep(0.16)

        try:
            if mode == "installed":
                wait_for(b"Initializing init", 90)
                return
            wait_for(b"BdsDxe: starting")
            time.sleep(2)
            key("down")
            key("ret")
            wait_for(b"Dual boot: select prepared disk")
            key("ret")
            if mode == "reject":
                wait_for(b"Need one unused ESP")
                return
            wait_for(b"FORMAT nvme0n1p3 nvme0n1p4")
            for char in "FORMAT nvme0n1p3 nvme0n1p4":
                key("spc" if char == " " else "shift-" + char.lower() if char.isupper() else char)
            key("ret")
            wait_for(b"INSTALLATION COMPLETE", 180)
        finally:
            vm.terminate()
            vm.wait(timeout=10)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        disk, parts = fixture(work)
        before = protected_hash(disk, parts)
        boot(disk, work, *sys.argv[1:], mode="install")
        if protected_hash(disk, parts) != before:
            raise RuntimeError("data outside selected partitions changed")
        config = run("mtype", "-i", f"{disk}@@{parts[2]['start'] * 512}",
                     "::/EFI/BOOT/limine.conf")
        if b"root=partuuid=" + parts[3]["uuid"].lower().encode() not in config.lower():
            raise RuntimeError("wrong installed root PARTUUID")
        boot(disk, work, *sys.argv[1:], mode="installed")
        with disk.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
            if data.find(b"disk root selected: nvme0n1p4") < 0:
                raise RuntimeError("installed system did not select p4")
        # A second installation must refuse to overwrite the populated pair.
        installed = protected_hash(disk, [])
        boot(disk, work, *sys.argv[1:], mode="reject")
        if protected_hash(disk, []) != installed or protected_hash(disk, parts) != before:
            raise RuntimeError("unexpected writes during boot or rejected reinstall")
        print("Dual boot: GPT, Linux EFI and Btrfs unchanged, new EFI selects p4")
