#!/usr/bin/env python3
"""Exercise a static library smoke package in an OpenSillicon QEMU guest."""
import argparse
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser()
parser.add_argument("--library", choices=("pcre2", "libffi", "glib", "pixman", "fontconfig", "cairo", "harfbuzz", "fribidi", "pango", "gdk-pixbuf", "dbus", "gtk3", "xfce-ui", "xfwm4", "xfce4-panel", "xfce-session"), default="pcre2")
parser.add_argument("--root-image", type=Path, help="Writable root disk for the XFCE guest check")
args = parser.parse_args()
library = args.library
if args.root_image and (library != "xfce-session" or not args.root_image.is_file()):
    parser.error("--root-image requires an existing XFCE test disk")
xfce_packages = (
    "xfce4-session", "xfwm4", "xfce4-panel", "xfce4-settings",
    "xfce4-input-settings", "xfce4-window-settings", "xfdesktop", "thunar", "xfce4-apps",
)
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
accel = os.environ.get("QEMU_ACCEL", "kvm" if os.access("/dev/kvm", os.R_OK | os.W_OK) else "tcg")
cpu = "host" if accel == "kvm" else "max"
cert = build / (library + "-test-tls/ca.pem")
key = build / (library + "-test-tls/server.key")
repo = build / "xfce-packages" if library == "xfce-session" else root / "src/tools/pkg/repo"
with (output / "pkg-server.log").open("wb") as diagnostics:
    server = subprocess.Popen([
        str(build / "pkg/pkg-server"), "--repo", str(repo),
        "--bind", "127.0.0.1", "--port", "8443", "--cert", str(cert),
        "--key", str(key),
    ], stdout=subprocess.DEVNULL, stderr=diagnostics)


def wait_for(process, expected, offset=0, timeout=60):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        text = log.read_text(errors="replace") if log.exists() else ""
        if expected in text[offset:]:
            return text
        failure = text.rfind("\nsh: command exited status", offset)
        if failure >= 0 and "\n/# " in text[failure:] and (expected.startswith(("Installed ", "Repository updated:", "XFCE_THUNAR_")) or expected.endswith(("_STATIC_OK", "_WINDOW_DRAWN", "_INPUT_READY", "_PERSISTENCE_OK"))):
            raise RuntimeError(f"Guest command failed while waiting for {expected!r}:\n{text[-4000:]}")
        if process.poll() is not None:
            raise RuntimeError(f"QEMU stopped while waiting for {expected!r}:\n{text[-4000:]}")
        time.sleep(0.1)
    raise TimeoutError(f"Missing {expected!r}:\n{text[-4000:]}")


def check_guest_exceptions(serial, offset):
    fault = re.search(r"^user exception pid=.*$", serial[offset:], re.MULTILINE)
    if fault:
        raise RuntimeError(f"Process fault during XFCE check: {fault.group(0)}")


try:
    with tempfile.TemporaryDirectory(prefix=library + "-qmp-") as temporary:
        qmp_path = str(Path(temporary) / "qmp.sock")
        boot_image = build / ("opensillicon.iso" if args.root_image else "opensillicon-live.iso")
        disk_options = ["-no-reboot"]
        if args.root_image:
            disk_options = ["-boot", "order=d", "-drive",
                            f"file={args.root_image.resolve()},if=none,id=xfce-root,format=raw",
                            "-device", "ide-hd,drive=xfce-root,bus=ide.0"]
        q = subprocess.Popen([
            qemu, "-accel", accel, "-machine", "q35", "-cpu", cpu,
            "-m", "2048" if library == "xfce-session" else "1024", "-smp", "2", "-drive",
            f"if=pflash,format=raw,readonly=on,file={firmware}",
            "-cdrom", str(boot_image),
            "-netdev", "user,id=net0,net=10.15.3.0/24,host=10.15.3.2,dhcpstart=10.15.3.15",
            "-device", "e1000,netdev=net0", "-display", "none", "-serial",
            "file:" + str(log), "-qmp", f"unix:{qmp_path},server=on,wait=off",
            *disk_options,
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

                def sendkey(key, duration=80):
                    qmp("human-monitor-command", {"command-line": f"sendkey {key} {duration}"})

                def type_command(command):
                    for character in command + "\n":
                        key_name = {
                            " ": "spc", "\n": "ret", "/": "slash",
                            ":": "shift-semicolon", ".": "dot",
                            "-": "minus", "_": "shift-minus",
                        }.get(character, character)
                        if "A" <= character <= "Z":
                            key_name = "shift-" + character.lower()
                        sendkey(key_name, 1)
                        time.sleep(0.035)

                def move_pointer(dx, dy):
                    while dx or dy:
                        x, y = max(-60, min(dx, 60)), max(-60, min(dy, 60))
                        qmp("human-monitor-command", {"command-line": f"mouse_move {x} {y}"})
                        dx, dy = dx - x, dy - y
                        time.sleep(0.04)

                def click_pointer():
                    qmp("human-monitor-command", {"command-line": "mouse_button 1"})
                    time.sleep(0.15)
                    qmp("human-monitor-command", {"command-line": "mouse_button 0"})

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
                    wait_for(q, "Installed twm ", offset, 90)
                if library in ("xfce-ui", "xfwm4", "xfce4-panel"):
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add dbus-smoke")
                    wait_for(q, "Installed dbus-smoke 1.16.0", offset, 90)
                if library in ("xfwm4", "xfce4-panel"):
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add xfce-ui-smoke")
                    wait_for(q, "Installed xfce-ui-smoke 4.20.0", offset, 90)
                if library == "xfce4-panel":
                    offset = len(log.read_text(errors="replace"))
                    type_command("doas /bin/pkg add xfwm4-smoke")
                    wait_for(q, "Installed xfwm4-smoke 4.20.0", offset, 90)
                if library == "xfce-session":
                    for component in xfce_packages:
                        offset = len(log.read_text(errors="replace"))
                        type_command(f"doas /bin/pkg add {component}")
                        wait_for(q, f"Installed {component} 4.20.0", offset, 90)
                offset = len(log.read_text(errors="replace"))
                type_command(f"doas /bin/pkg add {library}-smoke")
                wait_for(q, f"Installed {library}-smoke {version}", offset, 60)
                offset = len(log.read_text(errors="replace"))
                type_command("xfce-ui-smoke --with-session" if library == "xfce-session" else "dbus-run-session -- xfce-ui-smoke --with-panel" if library == "xfce4-panel" else "dbus-run-session -- xfce-ui-smoke --with-wm" if library == "xfwm4" else "dbus-run-session -- " + library + "-smoke" if library in ("dbus", "xfce-ui") else library + "-smoke")
                if library in ("xfwm4", "xfce4-panel", "xfce-session"):
                    try:
                        if library == "xfce-session":
                            for phase, filename in (("CREATE", "created.txt"), ("RENAME", "renamed.txt")):
                                wait_for(q, f"XFCE_THUNAR_{phase}_READY", offset, 120 if phase == "CREATE" else 45)
                                sendkey("ctrl-a")
                                time.sleep(0.12)
                                type_command(filename)
                            wait_for(q, "XFCE_THUNAR_DELETE_READY", offset, 45)
                            sendkey("ret")
                            wait_for(q, "XFCE_THUNAR_FILES_OK", offset, 30)
                            wait_for(q, "XFCE_WM_CONTROLS_READY", offset, 45)
                            sendkey("ctrl-f2")
                            wait_for(q, "XFCE_WM_WORKSPACE_2_OK", offset, 10)
                            sendkey("ctrl-f1")
                            wait_for(q, "XFCE_WM_WORKSPACE_1_OK", offset, 10)
                            for shortcut, marker in (("alt-f7", "MOVE"), ("alt-f8", "RESIZE")):
                                for key in (shortcut, "right", "right", "ret"):
                                    sendkey(key)
                                    time.sleep(0.15)
                                wait_for(q, f"XFCE_WM_{marker}_OK", offset, 10)
                        ready = wait_for(q, "XFCE_SESSION_INPUT_READY" if library == "xfce-session" else "XFWM4_INPUT_READY", offset, 75)
                    except Exception:
                        qmp("screendump", {"filename": str(output / "failure.png"), "format": "png"})
                        raise
                    sendkey("spc", 100)
                    if library in ("xfce4-panel", "xfce-session"):
                        plugins = ("applicationsmenu", "tasklist", "clock")
                        if library == "xfce-session":
                            plugins += ("pager", "actions")
                        for name in plugins:
                            wait_for(q, "name=" + name + ", id=", offset, 20)
                    time.sleep(0.5)
                    qmp("screendump", {"filename": str(output / "window.png"), "format": "png"})
                    if library == "xfce-session":
                        wait_for(q, "XFCE_SESSION_KEY_OK", offset, 10)
                        coordinates = re.search(r"XFCE_SESSION_INPUT_READY dx=(-?\d+) dy=(-?\d+)", ready[offset:])
                        dx, dy = map(int, coordinates.groups())
                        move_pointer(dx, dy)
                        click_pointer()
                        wait_for(q, "XFCE_SESSION_MOUSE_OK", offset, 10)
                elif library in ("gtk3", "xfce-ui"):
                    wait_for(q, library.upper() + "_WINDOW_DRAWN", offset, 45)
                    qmp("screendump", {"filename": str(output / "window.png"), "format": "png"})
                wait_for(q, library.upper() + "_STATIC_OK", offset, 65 if library == "xfce-session" else 30)
                serial = wait_for(q, "/# ", offset, 30)
                if library == "xfce-session":
                    check_guest_exceptions(serial, offset)
                    offset = len(log.read_text(errors="replace"))
                    type_command("startx")
                    wait_for(q, "startx: TinyX, twm and xterm launched", offset, 30)
                    # The launcher places xterm at +40+40. Position the mouse there for twm's focus policy.
                    move_pointer(-1920, -1080)
                    move_pointer(120, 90)
                    click_pointer()
                    type_command("exit")
                    wait_for(q, "/# ", offset, 30)
                    print("TWM_AFTER_XFCE_PASS")
                    if args.root_image:
                        config = re.search(r"^XFCE_SESSION_CONFIG (/[A-Za-z0-9._/-]+)$", ready, re.MULTILINE)
                        if not config:
                            raise RuntimeError("The XFCE check did not report its configuration directory")
                        offset = len(log.read_text(errors="replace"))
                        type_command("sync")
                        flushed = wait_for(q, "/# ", offset, 30)
                        if "sh: command exited status" in flushed[offset:]:
                            raise RuntimeError("Could not sync the XFCE test disk")
                        offset = len(log.read_text(errors="replace"))
                        qmp("system_reset")
                        wait_for(q, "/% ", offset, 60)
                        offset = len(log.read_text(errors="replace"))
                        type_command("xfce-ui-smoke --reload-session " + config.group(1))
                        wait_for(q, "XFCE_SESSION_PERSISTENCE_OK", offset, 75)
                        serial = wait_for(q, "/# ", offset, 30)
                        check_guest_exceptions(serial, offset)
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
