#!/usr/bin/env python3
"""Exercise a static library smoke package in an OpenSillicon QEMU guest."""
import argparse
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument("--library", choices=("pcre2", "libffi", "glib", "pixman", "fontconfig", "cairo", "harfbuzz", "fribidi", "pango", "gdk-pixbuf", "dbus", "gtk3", "xfce-ui", "xfwm4", "xfce4-panel", "xfce-session"), default="pcre2")
library = parser.parse_args().library
version = {"pcre2": "10.49", "libffi": "3.4.8", "glib": "2.80.5", "pixman": "0.42.2", "fontconfig": "2.15.0", "cairo": "1.18.4", "harfbuzz": "10.2.0", "fribidi": "1.0.16", "pango": "1.54.0", "gdk-pixbuf": "2.42.12", "dbus": "1.16.0", "gtk3": "3.24.43", "xfce-ui": "4.20.0", "xfwm4": "4.20.0", "xfce4-panel": "4.20.0", "xfce-session": "4.20.0"}[library]
root = Path(__file__).resolve().parents[3]
build = root / "src/build"
output = build / (library + "-system-check")
output.mkdir(parents=True, exist_ok=True)
log = output / "serial.log"
log.unlink(missing_ok=True)
firmware = os.environ.get("OVMF_CODE")
if not firmware or not Path(firmware).is_file():
    raise SystemExit("OVMF_CODE must name a readable UEFI firmware image")
qemu = os.environ.get("QEMU", "qemu-system-x86_64")
cert = build / (library + "-test-tls/ca.pem")
key = build / (library + "-test-tls/server.key")
server = subprocess.Popen([
    str(build / "pkg/pkg-server"), "--repo", str(root / "src/tools/pkg/repo"),
    "--bind", "0.0.0.0", "--port", "8443", "--cert", str(cert),
    "--key", str(key),
], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)


def wait_for(process, expected, offset=0, timeout=60):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        text = log.read_text(errors="replace") if log.exists() else ""
        if expected in text[offset:]:
            return text
        failure = text.rfind("\nsh: command exited status", offset)
        if failure >= 0 and "\n/# " in text[failure:] and (expected.startswith("Installed ") or expected.startswith("Repository updated:") or expected.endswith("_STATIC_OK") or expected.endswith("_WINDOW_DRAWN") or expected.endswith("_INPUT_READY")):
            raise RuntimeError(f"Guest command failed while waiting for {expected!r}:\n{text[-4000:]}")
        if process.poll() is not None:
            raise RuntimeError(f"QEMU stopped while waiting for {expected!r}:\n{text[-4000:]}")
        time.sleep(0.1)
    raise TimeoutError(f"Missing {expected!r}:\n{text[-4000:]}")


try:
    with tempfile.TemporaryDirectory(prefix=library + "-qmp-") as temporary:
        qmp_path = str(Path(temporary) / "qmp.sock")
        q = subprocess.Popen([
            qemu, "-accel", "kvm", "-machine", "q35", "-cpu", "host",
            "-m", "2048" if library == "xfce-session" else "1024", "-smp", "2", "-drive",
            f"if=pflash,format=raw,readonly=on,file={firmware}",
            "-cdrom", str(build / "opensillicon-live.iso"),
            "-netdev", "user,id=net0,net=10.15.3.0/24,host=10.15.3.2,dhcpstart=10.15.3.15",
            "-device", "e1000,netdev=net0", "-display", "none", "-serial",
            "file:" + str(log), "-qmp", f"unix:{qmp_path},server=on,wait=off",
            "-no-reboot",
        ], stderr=subprocess.PIPE)
        try:
            wait_for(q, "/% ")
            with socket.socket(socket.AF_UNIX) as control:
                control.settimeout(5)
                control.connect(qmp_path)
                stream = control.makefile("rwb", buffering=0)
                stream.readline()

                def qmp(command, arguments=None):
                    request = {"execute": command, "arguments": arguments or {}}
                    stream.write((json.dumps(request) + "\n").encode())
                    while True:
                        response = json.loads(stream.readline())
                        if "return" in response:
                            return response["return"]
                        if "error" in response:
                            raise RuntimeError(response)

                qmp("qmp_capabilities")

                def type_command(command):
                    for character in command + "\n":
                        key_name = {
                            " ": "spc", "\n": "ret", "/": "slash",
                            ":": "shift-semicolon", ".": "dot",
                            "-": "minus", "_": "shift-minus",
                        }.get(character, character)
                        if "A" <= character <= "Z":
                            key_name = "shift-" + character.lower()
                        qmp("human-monitor-command", {
                            "command-line": "sendkey " + key_name + " 1"
                        })
                        time.sleep(0.035)

                deadline = time.monotonic() + 90
                while time.monotonic() < deadline:
                    offset = len(log.read_text(errors="replace"))
                    type_command("ifconfig")
                    try:
                        wait_for(q, "inet 10.15.3.", offset, 4)
                        break
                    except TimeoutError:
                        continue
                else:
                    raise TimeoutError("guest did not acquire its DHCP lease")

                type_command("doas /bin/pkg repo https://10.15.3.2:8443")
                offset = len(log.read_text(errors="replace"))
                type_command("doas /bin/pkg update")
                wait_for(q, "Repository updated:", offset, 60)
                if library in ("gtk3", "xfce-ui", "xfwm4", "xfce4-panel", "xfce-session"):
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add twm")
                    wait_for(q, "Installed twm 1.0.1", offset, 90)
                if library in ("xfce-ui", "xfwm4", "xfce4-panel", "xfce-session"):
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add dbus-smoke")
                    wait_for(q, "Installed dbus-smoke 1.16.0", offset, 90)
                if library in ("xfwm4", "xfce4-panel", "xfce-session"):
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add xfce-ui-smoke")
                    wait_for(q, "Installed xfce-ui-smoke 4.20.0", offset, 90)
                if library in ("xfce4-panel", "xfce-session"):
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add xfwm4-smoke")
                    wait_for(q, "Installed xfwm4-smoke 4.20.0", offset, 90)
                if library == "xfce-session":
                    for component in ("xfce4-panel", "xfsettingsd", "xfdesktop", "thunar"):
                        offset = len(log.read_text(errors="replace"))
                        type_command(f"doas /bin/pkg add {component}-smoke")
                        wait_for(q, f"Installed {component}-smoke 4.20.0", offset, 90)
                offset = len(log.read_text(errors="replace"))
                type_command(f"doas /bin/pkg add {library}-smoke")
                wait_for(q, f"Installed {library}-smoke {version}", offset, 60)
                offset = len(log.read_text(errors="replace"))
                type_command("dbus-run-session -- xfce-ui-smoke --with-session" if library == "xfce-session" else "dbus-run-session -- xfce-ui-smoke --with-panel" if library == "xfce4-panel" else "dbus-run-session -- xfce-ui-smoke --with-wm" if library == "xfwm4" else "dbus-run-session -- " + library + "-smoke" if library in ("dbus", "xfce-ui") else library + "-smoke")
                if library in ("xfwm4", "xfce4-panel", "xfce-session"):
                    try:
                        wait_for(q, "XFCE_SESSION_INPUT_READY" if library == "xfce-session" else "XFWM4_INPUT_READY", offset, 55)
                    except Exception:
                        qmp("screendump", {"filename": str(output / "failure.png"), "format": "png"})
                        raise
                    qmp("human-monitor-command", {"command-line": "sendkey spc 100"})
                    if library in ("xfce4-panel", "xfce-session"):
                        for name in ("applicationsmenu", "tasklist", "clock"):
                            wait_for(q, "name=" + name + ", id=", offset, 20)
                    time.sleep(0.5)
                    qmp("screendump", {"filename": str(output / "window.png"), "format": "png"})
                elif library in ("gtk3", "xfce-ui"):
                    wait_for(q, library.upper() + "_WINDOW_DRAWN", offset, 45)
                    qmp("screendump", {"filename": str(output / "window.png"), "format": "png"})
                wait_for(q, library.upper() + "_STATIC_OK", offset, 65 if library == "xfce-session" else 30)
                wait_for(q, "/# ", offset, 30)
                print(library.upper() + "_SYSTEM_PASS: static library execution")
        finally:
            q.terminate()
            try:
                q.wait(timeout=5)
            except subprocess.TimeoutExpired:
                q.kill()
                q.wait()
finally:
    server.terminate()
    try:
        server.wait(timeout=5)
    except subprocess.TimeoutExpired:
        server.kill()
        server.wait()
