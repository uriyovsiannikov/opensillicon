"""Boot a disposable SilliconFS image, without changing the normal Live ISO."""
import os
from pathlib import Path
import shutil
import subprocess
import time

build = Path(os.environ["BUILD_DIR"])
out = build / "rtld-check"
tree = out / "tree"
for name in ("EFI/BOOT", "limine", "boot"):
    (tree / name).mkdir(parents=True, exist_ok=True)
shutil.copy("src/limine/BOOTX64.EFI", tree / "EFI/BOOT")
shutil.copy("src/limine/limine-uefi-cd.bin", tree / "limine")
for file in (build / "kernel.elf", build / "initramfs.cpio", out / "root.img"):
    shutil.copy(file, tree / "boot")
(tree / "limine.conf").write_text("""timeout: 0
/ rtld-check
    protocol: limine
    path: boot():/boot/kernel.elf
    module_path: boot():/boot/initramfs.cpio
    module_string: initramfs
    module_path: boot():/boot/root.img
    module_string: live-root
""")
iso = out / "test.iso"
subprocess.run([os.environ["XORRISO"], "-as", "mkisofs", "-R", "-r", "-J",
                "--efi-boot", "limine/limine-uefi-cd.bin", "-efi-boot-part",
                "--efi-boot-image", "--protective-msdos-label", tree, "-o", iso], check=True)
log = out / "serial.log"
log.write_text("")
q = subprocess.Popen([os.environ["QEMU"], "-accel", "tcg", "-machine", "q35",
                      "-cpu", "max", "-m", "1024", "-drive",
                      "if=pflash,format=raw,readonly=on,file=" + os.environ["OVMF_CODE"],
                      "-cdrom", iso, "-nic", "none", "-display", "none",
                      "-monitor", "none", "-serial", "file:" + str(log), "-no-reboot"])
try:
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        data = log.read_text(errors="replace")
        if "RTLD_CHECK_PASS" in data or "halting" in data or q.poll() is not None:
            break
        time.sleep(0.1)
    for expected in ("Hello from OpenSillicon!", "ET_EXEC TLS and COPY", "fixture fini",
                     "ld-opensillicon: libfixture.so.1", "Available commands:", "RTLD_CHECK_PASS"):
        if expected not in data:
            raise SystemExit(data + "\nMissing " + expected)
    print("RTLD_CHECK_PASS")
finally:
    q.terminate()
    q.wait()
