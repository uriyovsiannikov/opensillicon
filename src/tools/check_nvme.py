"""Boot temporary NVMe disks and verify the kernel wrote its boot log."""
import mmap
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


def check(sector, work, cpus=1, mode=None):
    disk = work / "disk.img"
    shutil.copyfile(root, disk)
    serial = work / "serial.log"
    machine = "q35,pit=off" if mode == "x2apic" else "q35"
    command = [
        qemu, "-machine", machine, "-cpu", cpu, "-m", "1024M",
        "-drive", f"if=pflash,format=raw,readonly=on,file={ovmf}",
        "-cdrom", iso, "-drive", f"file={disk},if=none,id=d,format=raw",
        "-device", f"nvme,drive=d,serial=OSTEST,logical_block_size={sector},"
                   f"physical_block_size={sector}",
        "-nic", "none", "-display", "none", "-no-reboot",
        "-serial", f"file:{serial}",
    ]
    if mode:
        command.extend(["-accel", "kvm", "-smp", str(cpus)])
    with subprocess.Popen(command, stdin=subprocess.DEVNULL) as vm:
        try:
            deadline = time.monotonic() + 90
            while vm.poll() is None and time.monotonic() < deadline:
                if serial.exists() and b"Initializing init" in serial.read_bytes():
                    break
                time.sleep(0.25)
            else:
                if serial.exists():
                    print(serial.read_text(errors="replace")[-2000:])
                raise RuntimeError(f"NVMe {sector}: boot failed")
        finally:
            vm.terminate()
            try:
                vm.wait(timeout=5)
            except subprocess.TimeoutExpired:
                vm.kill()
    with disk.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        markers = [b"disk root selected: nvme0n1", f"bytes/sector={sector}".encode()]
        if mode:
            markers.extend([f"{mode} ready".encode(), f"cpus {cpus} online {cpus};".encode()])
        if mode == "x2apic":
            # Limit the check to the boot log. The on-disk kernel also
            # contains both calibration log strings in its read-only data.
            start = data.find(b"\nx2apic ready\n")
            log = data[start:start + 512]
            if (start < 0 or b"timer: calibrating LAPIC against TSC\n" not in log
                    or b"timer: calibrating LAPIC against PIT\n" in log
                    or b"scheduler timer ready\n" not in log):
                raise RuntimeError(f"unexpected timer initialization: {log!r}")
        for marker in markers:
            if data.find(marker) < 0:
                raise RuntimeError(f"missing boot log entry {marker!r}")
    print(f"NVMe {sector}: root mounted, boot log persisted, init started")


if __name__ == "__main__":
    if sys.argv[1] == "--apic":
        qemu, ovmf, iso, root = sys.argv[2:]
        for mode, cpus, feature in (("xapic", 4, "off"), ("x2apic", 14, "on")):
            cpu = f"host,x2apic={feature}"
            with tempfile.TemporaryDirectory() as directory:
                check(512, Path(directory), cpus, mode)
            print(f"{mode}: {cpus} CPUs online")
        sys.exit(0)
    qemu, cpu, ovmf, iso, root = sys.argv[1:]
    for size in (512, 4096):
        with tempfile.TemporaryDirectory() as directory:
            check(size, Path(directory))
