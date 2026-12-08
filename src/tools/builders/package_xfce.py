#!/usr/bin/env python3
"""Build installable native XFCE 4.20 packages from the staged releases."""

import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parents[3]
BUILD = ROOT / "src/build"
REPO = BUILD / "xfce-packages/_pkges"
XDG = "etc/xdg"
CHANNELS = f"{XDG}/xfce4/xfconf/xfce-perchannel-xml"


def install(stage, component, files=(), binaries=(), license_file=None):
    source = BUILD / component / "stage/usr"
    for name in files:
        target = stage / "usr" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if (source / name).is_dir():
            shutil.copytree(source / name, target, dirs_exist_ok=True)
        else:
            shutil.copy2(source / name, target)
    for name in binaries:
        target = stage / "usr" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["strip", "--strip-all", "-o", target, source / name], check=True)
        target.chmod(0o755)
    if license_file:
        target = stage / "usr/share/licenses" / component / license_file
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(BUILD / component / "source" / license_file, target)


def replace(path, old, new):
    text = path.read_text()
    if old not in text:
        raise ValueError(f"{path}: missing {old!r}")
    path.write_text(text.replace(old, new))


def icon_index(path, name, directories, inherits=None):
    path.mkdir(parents=True, exist_ok=True)
    lines = ["[Icon Theme]", f"Name={name}", f"Comment={name} icon theme",
             f"Directories={','.join(directories)}"]
    if inherits:
        lines.append(f"Inherits={inherits}")
    for directory in directories:
        size = directory.split("x", 1)[0]
        lines.extend(["", f"[{directory}]", f"Size={size}", "Type=Fixed"])
    (path / "index.theme").write_text("\n".join(lines) + "\n")


def icons(stage):
    release = "tango-icon-theme-0.8.90"
    archive = BUILD / f"tango-icons/download/{release}.tar.bz2"
    sha256 = "e94004fa9aa6a7250ac4db6180e96f9c147db617c0d8e7fc8c9e2c42924e990c"
    if not archive.exists():
        archive.parent.mkdir(parents=True, exist_ok=True)
        url = f"https://tango.freedesktop.org/releases/{archive.name}"
        with tempfile.TemporaryDirectory(dir=archive.parent) as temporary:
            download = Path(temporary) / archive.name
            subprocess.run(["curl", "--fail", "--location", "--retry", "3", url,
                            "--output", download], check=True)
            if hashlib.sha256(download.read_bytes()).hexdigest() != sha256:
                raise ValueError(f"Unexpected checksum for {url}")
            download.replace(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != sha256:
        raise ValueError(f"Unexpected checksum for {archive}")

    themes = stage / "usr/share/icons"
    tango = themes / "Tango"
    directories = set()
    with tarfile.open(archive) as icons_tar:
        for entry in icons_tar:
            parts = Path(entry.name).parts
            if not entry.isfile() or len(parts) != 4 or not entry.name.endswith(".png"):
                continue
            if parts[0] != release or parts[1] != "32x32":
                continue
            target = tango.joinpath(*parts[1:])
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(icons_tar.extractfile(entry).read())
            directories.add("/".join(parts[1:3]))
        (tango / "COPYING").write_bytes(icons_tar.extractfile(f"{release}/COPYING").read())
    icon_index(tango, "Tango", sorted(directories), inherits="hicolor")

    hicolor_directories = (
        "16x16/apps", "16x16/stock/navigation", "22x22/actions", "24x24/actions",
        "24x24/apps", "24x24/stock/navigation", "32x32/apps", "32x32/status", "48x48/actions",
        "48x48/apps", "64x64/apps", "96x96/actions", "96x96/apps",
        "128x128/apps", "128x128/devices",
    )
    hicolor = themes / "hicolor"
    icon_index(hicolor, "Hicolor", hicolor_directories)
    missing_icon = "32x32/status/image-missing.png"
    (hicolor / missing_icon).parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(tango / missing_icon, hicolor / missing_icon)


def session(stage):
    install(stage, "xfce4-session", [
        f"{CHANNELS}/xfce4-session.xml",
        "share/applications/xfce4-session-logout.desktop",
        "share/icons",
    ], ["bin/xfce4-session", "bin/xfce4-session-logout"], "COPYING")
    install(stage, "iceauth", binaries=["bin/iceauth"], license_file="COPYING")
    install(stage, "dbus", ["share/dbus-1"], [
        "bin/dbus-daemon", "bin/dbus-run-session", "bin/dbus-send", "bin/dbus-uuidgen",
        "bin/dbus-update-activation-environment",
    ], "COPYING")
    install(stage, "xfconf", ["share/dbus-1/services/org.xfce.Xfconf.service"], [
        "bin/xfconf-query", "lib/xfce4/xfconf/xfconfd",
    ], "COPYING")
    install(stage, "glib", binaries=["libexec/gio-launch-desktop"], license_file="COPYING")
    replace(stage / "usr" / CHANNELS / "xfce4-session.xml",
            'value="Thunar"', 'value="thunar"')
    icons(stage)


def panel(stage):
    install(stage, "xfce4-panel", [
        "share/xfce4/panel", "share/applications/panel-preferences.desktop", "share/icons",
    ], ["bin/xfce4-panel"], "COPYING")
    install(stage, "garcon", [
        f"{XDG}/menus/xfce-applications.menu", "share/desktop-directories",
    ], license_file="COPYING")
    defaults = Path(__file__).with_name("xfce-panel-default.xml")
    for path in (f"{CHANNELS}/xfce4-panel.xml", f"{XDG}/xfce4/panel/default.xml"):
        target = stage / "usr" / path
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(defaults, target)


def settings(stage):
    install(stage, "xfce4-settings", [
        f"{CHANNELS}/xsettings.xml",
        f"{XDG}/menus/xfce-settings-manager.menu",
        f"{XDG}/autostart/xfsettingsd.desktop",
        "share/applications/xfce-settings-manager.desktop",
        "share/applications/xfce-ui-settings.desktop", "share/icons",
    ], [
        "bin/xfsettingsd", "bin/xfce4-settings-manager", "bin/xfce4-appearance-settings",
    ], "COPYING")
    install(stage, "fontconfig", ["etc/fonts/fonts.conf"], license_file="COPYING")
    replace(stage / "usr" / CHANNELS / "xsettings.xml",
            'name="IconThemeName" type="string" value="Adwaita"',
            'name="IconThemeName" type="string" value="Tango"')


def input_settings(stage):
    install(stage, "xfce4-settings", [
        "share/applications/xfce-keyboard-settings.desktop",
        "share/applications/xfce-mouse-settings.desktop",
        "share/applications/xfce4-accessibility-settings.desktop",
    ], ["bin/xfce4-keyboard-settings", "bin/xfce4-mouse-settings",
        "bin/xfce4-accessibility-settings"])


def window_manager(stage):
    install(stage, "xfwm4", ["share/xfwm4", "share/themes/Default", "share/icons"],
            ["bin/xfwm4"], "COPYING")
    install(stage, "libxfce4ui", [f"{CHANNELS}/xfce4-keyboard-shortcuts.xml"],
            license_file="COPYING")


def window_settings(stage):
    install(stage, "xfwm4", [
        "share/applications/xfce-wm-settings.desktop",
        "share/applications/xfce-wmtweaks-settings.desktop",
        "share/applications/xfce-workspaces-settings.desktop",
    ], ["bin/xfwm4-settings", "bin/xfwm4-tweaks-settings", "bin/xfwm4-workspace-settings"])


def desktop(stage):
    install(stage, "xfdesktop", [
        "share/backgrounds", "share/pixmaps", "share/icons",
        "share/applications/xfce-backdrop-settings.desktop",
    ], ["bin/xfdesktop", "bin/xfdesktop-settings"], "COPYING")


def file_manager(stage):
    install(stage, "thunar", [
        f"{XDG}/Thunar/uca.xml", "share/Thunar", "share/icons", "share/dbus-1/services",
        "share/applications/thunar.desktop", "share/applications/thunar-bulk-rename.desktop",
    ], ["bin/thunar"], "COPYING")
    for service in (stage / "usr/share/dbus-1/services").glob("*.service"):
        replace(service, "Exec=/usr/bin/Thunar ", "Exec=/usr/bin/thunar ")


def application_helpers(stage):
    install(stage, "exo", ["share/pixmaps"], ["bin/exo-open", "bin/exo-desktop-item-edit"], "COPYING")
    install(stage, "xfce4-settings", [
        f"{XDG}/xfce4/helpers.rc",
        "share/xfce4/helpers",
        "share/applications/xfce4-file-manager.desktop",
        "share/applications/xfce4-terminal-emulator.desktop",
    ], ["bin/xfce4-mime-helper"])
    replace(stage / "usr" / XDG / "xfce4/helpers.rc",
            "TerminalEmulator=xfce4-terminal", "TerminalEmulator=xterm")
    replace(stage / "usr/share/xfce4/helpers/xterm.desktop",
            "X-XFCE-Commands=%B;", "X-XFCE-Commands=%B -e /bin/sh --xterm;")


def main():
    REPO.mkdir(parents=True, exist_ok=True)
    packages = [
        ("xfce4-session", session, "XFCE session manager, D-Bus and Xfconf"),
        ("xfwm4", window_manager, "XFCE window manager and default theme"),
        ("xfce4-panel", panel, "XFCE panel with statically linked plugins"),
        ("xfce4-settings", settings, "XFCE settings manager, daemon and appearance"),
        ("xfce4-input-settings", input_settings, "XFCE keyboard, mouse and accessibility settings"),
        ("xfce4-window-settings", window_settings, "XFCE window and workspace settings"),
        ("xfdesktop", desktop, "XFCE desktop, wallpaper and desktop settings"),
        ("thunar", file_manager, "XFCE file manager"),
        ("xfce4-apps", application_helpers, "XFCE application launchers and helpers"),
    ]
    for name, populate, description in packages:
        with tempfile.TemporaryDirectory(prefix=f"{name}-", dir=BUILD) as temporary:
            populate(Path(temporary))
            subprocess.run([BUILD / "pkg/pkg-build", name, "4.20.0", temporary,
                            REPO / f"{name}-4.20.0.spkg", description], check=True)


if __name__ == "__main__":
    main()
