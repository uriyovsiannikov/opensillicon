"""Exercise the Live installer on a private GPT image with FAT32 and Btrfs."""
import hashlib
import json
import mmap
import os
import struct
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


def build_test_uki(work, kernel):
    """Use a private initramfs, never the host's root or kernel arguments."""
    stub = Path(os.environ.get("ARCH_TEST_STUB", "/usr/lib/systemd/boot/efi/linuxx64.efi.stub"))
    raw = stub.read_bytes()
    pe = struct.unpack_from("<I", raw, 60)[0]
    base = struct.unpack_from("<Q", raw, pe + 48)[0]
    rva = struct.unpack_from("<I", raw, pe + 80)[0]
    (work / "cmdline").write_bytes(b"console=ttyS0 loglevel=7 rdinit=/init panic=-1\0")
    (work / "osrel").write_text("ID=test\nNAME=Workstation\n")
    root = work / "initramfs"
    root.mkdir()
    run("cc", "-nostdlib", "-static", "-x", "assembler", "-", "-o", root / "init",
        input=b".global _start\n_start: mov $34, %eax; syscall; jmp _start\n")
    run(sys.executable, "src/tools/packers/mkinitramfs.py", root, work / "initrd")
    options = []
    for name, file in (("osrel", work / "osrel"), ("cmdline", work / "cmdline"),
                       ("linux", Path(kernel)), ("initrd", work / "initrd")):
        rva = (rva + 4095) & ~4095
        options.extend(["--add-section", f".{name}={file}",
                        "--change-section-vma", f".{name}={base+rva:#x}",
                        "--set-section-flags", f".{name}=contents,alloc,load,readonly,data"])
        rva += file.stat().st_size
    run("objcopy", *options, stub, work / "test.efi")


def fixture(work, kernel):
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
    if kernel:
        build_test_uki(work, kernel)
        run("mmd", "-i", esp, "::/EFI", "::/EFI/Vendor", "::/EFI/Example",
            "::/EFI/Other", "::/EFI/Linux")
        run("mcopy", "-i", esp, work / "test.efi", "::/EFI/Vendor/Workstation-6.15.3-test-x64.efi")
        run("mcopy", "-i", esp, marker, "::/EFI/Linux/broken.efi")
        for path in ("Example/GRUBX64.EFI", "Other/grubx64.efi", "Other/shimx64.efi",
                     "Vendor/BOOTX64.EFI"):
            run("mcopy", "-i", esp, "src/build/storage/reboot.efi", "::/EFI/" + path)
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


def boot(disk, work, qemu, ovmf, iso, variables, mode, before_select=None, before_confirm=None):
    nvram = work / "vars.fd"
    shutil.copyfile(variables, nvram)
    log = work / mode
    # The Linux systemd stub updates its own ESP seed files during boot.
    # Run only that guest in a disposable overlay. Keep all installer,
    # OpenSillicon and firmware action writes visible to the hash checks.
    overlay = ",snapshot=on" if mode == "uki" else ""
    command = [qemu, "-machine", "q35", "-accel", "tcg", "-cpu", "max", "-m", "1024M",
               "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf}",
               "-drive", f"if=pflash,format=raw,file={nvram}",
               "-drive", f"file={disk},if=none,id=d,format=raw{overlay}",
               "-device", "nvme,drive=d,serial=DUALTEST", "-nic", "none",
               "-display", "none", "-serial", f"file:{log}", "-monitor", "stdio"]
    if mode in ("install", "reject", "cancel", "changed"):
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
            for _ in range({"reboot": 4, "shutdown": 5}.get(mode, 1)):
                key("down")
            key("ret")
            if mode == "shutdown":
                if vm.wait(timeout=20) != 0:
                    raise RuntimeError("firmware shutdown failed")
                return
            if mode == "reboot":
                for _ in range(100):
                    if log.read_bytes().count(b"BdsDxe: starting") >= 2:
                        return
                    time.sleep(0.2)
                raise RuntimeError("firmware reboot failed")
            if mode == "uki":
                wait_for(b"Run /init as init process", 90)
                return
            wait_for(b"Dual boot: select prepared disk")
            if before_select:
                before_select()
            key("ret")
            if mode == "reject":
                wait_for(b"Need one unused ESP")
                return
            wait_for(b"FORMAT nvme0n1p3 nvme0n1p4")
            if mode == "cancel":
                key("esc")
                wait_for(b"Installation cancelled")
                return
            if before_confirm:
                before_confirm()
            for char in "FORMAT nvme0n1p3 nvme0n1p4":
                key("spc" if char == " " else "shift-" + char.lower() if char.isupper() else char)
            key("ret")
            if mode == "changed":
                wait_for(b"INSTALLATION FAILED at rechecking prepared partitions")
                return
            wait_for(b"INSTALLATION COMPLETE", 180)
        finally:
            vm.terminate()
            vm.wait(timeout=10)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        kernel = os.environ.get("EFI_TEST_KERNEL") or os.environ.get("ARCH_TEST_KERNEL")
        disk, parts = fixture(work, kernel)
        before = protected_hash(disk, parts)
        boot(disk, work, *sys.argv[1:], mode="install")
        if protected_hash(disk, parts) != before:
            raise RuntimeError("data outside selected partitions changed")
        config = run("mtype", "-i", f"{disk}@@{parts[2]['start'] * 512}",
                     "::/EFI/BOOT/limine.conf")
        if b"root=partuuid=" + parts[3]["uuid"].lower().encode() not in config.lower():
            raise RuntimeError("wrong installed root PARTUUID")
        if kernel:
            prefix = f" path: guid({parts[0]['uuid']}):/EFI/"
            expected = [(prefix + path).lower().encode() for path in (
                "Vendor/Workstation-6.15.3-test-x64.efi", "Other/shimx64.efi", "Example/grubx64.efi")]
            actual = [line for line in config.lower().splitlines() if b"path: guid(" in line]
            if actual != expected or len(config) <= 512:
                raise RuntimeError(f"unexpected EFI menu: {config!r}")
            boot(disk, work, *sys.argv[1:], mode="uki")
            print("Linux reached the private initramfs via Limine")
            for action in ("reboot", "shutdown"):
                boot(disk, work, *sys.argv[1:], mode=action)
                print(f"UEFI {action} passed")
        elif b"protocol: efi" in config:
            raise RuntimeError("spurious Linux boot entry")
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
