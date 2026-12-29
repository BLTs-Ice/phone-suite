"""Check the native pacman payload and optionally compare it with a clean image."""

import argparse
import json
import re
import runpy
from pathlib import Path, PurePosixPath
import subprocess
import tarfile


def check(package, image=None, pkgrel="1"):
    root = Path(__file__).resolve().parents[1]
    lock = (root / "components.lock").read_bytes()
    version = json.loads(lock)["version"]
    assert re.fullmatch(r"[1-9][0-9]*(?:\.[0-9]+)?", pkgrel)
    match = re.fullmatch(rf"(phone-suite(?:-tablet)?)-{re.escape(version)}-{re.escape(pkgrel)}-(aarch64|armv7h)\.pkg\.tar\.zst", package.name)
    assert match, package.name
    edition, arch = match.groups()
    tablet = edition == "phone-suite-tablet"
    matches_abi = runpy.run_path(str(root / "suite"))["matches_abi"]
    files = {}
    shell = "usr/share/omarchy/shell/"
    links = {shell + "controlcenter/qmldir": "/var/lib/phone-suite-shell/controlcenter",
             shell + "plugins/status/qmldir": "/var/lib/phone-suite-shell/status"}
    additions = {shell + "controlcenter/PhoneSuiteControlCenter.qml",
                 shell + "controlcenter/PhoneSuiteControlCenterModules.qml",
                 shell + "plugins/status/PhoneSuiteStatusCluster.qml"}
    # Use bsdtar for zstd support even on versions of Python before 3.14.
    with subprocess.Popen(["bsdtar", "-cf", "-", "@" + str(package)], stdout=subprocess.PIPE) as tool:
        with tarfile.open(fileobj=tool.stdout, mode="r|") as archive:
            for entry in archive:
                path = entry.name.removeprefix("./").rstrip("/")
                assert entry.uid == entry.gid == 0
                assert ".." not in PurePosixPath(path).parts and not path.startswith("/")
                if entry.issym():
                    assert path in links and links.pop(path) == entry.linkname
                    if image:
                        assert not (image / path).exists() and not (image / path).is_symlink()
                    continue
                assert entry.mode & 0o7022 == 0, path
                if entry.isdir():
                    assert path == "usr" or path.startswith("usr/")
                    if image:
                        assert not (image / path).is_symlink(), path
                    continue
                assert entry.isfile() and path not in files, path
                if path not in (".BUILDINFO", ".MTREE", ".PKGINFO", ".INSTALL"):
                    assert path.startswith("usr/")
                    if path.startswith("usr/share/omarchy/"):
                        assert path in additions or path.startswith((
                            shell + "plugins/panels/cellular/", "usr/share/omarchy/icons/")), path
                    if path.startswith("usr/bin/") or path == "usr/lib/phone-suite/messages-agent":
                        assert entry.mode == 0o755
                    if image:
                        assert not (image / path).exists() and not (image / path).is_symlink(), path
                files[path] = archive.extractfile(entry).read()
        assert not tool.stdout.read().strip(b"\0")
        assert tool.wait(timeout=20) == 0
    metadata = files[".PKGINFO"].decode().splitlines()
    assert not links and additions <= files.keys()
    device = root / "packaging/device"
    for installed, source in {
        ".INSTALL": "phone-suite.install",
        "usr/share/libalpm/hooks/phone-suite-shell.hook": "phone-suite-shell.hook",
        "usr/lib/phone-suite/select-shell": "select-shell",
        "usr/lib/phone-suite/imports/controlcenter": "controlcenter.qmldir",
        "usr/lib/phone-suite/imports/status": "status.qmldir",
        "usr/bin/phone-suite-update": "phone-suite-update",
        "usr/lib/phone-suite/install-update": "install-update",
        "usr/share/polkit-1/actions/org.omarchy.phone-suite.policy": "org.omarchy.phone-suite.policy",
    }.items():
        assert files[installed] == (device / source).read_bytes(), installed
    pin = json.loads(lock)["omarchy_a"]
    profiles = {"stock.sha256": {k: v for k, v in pin["files"].items() if k.endswith(".qml")}}
    for commit, hashes in pin.get("compatible_shells", {}).items():
        assert hashes.keys() == profiles["stock.sha256"].keys()
        profiles[f"stock-{commit}.sha256"] = hashes
    assert {Path(p).name for p in files if p.startswith("usr/lib/phone-suite/stock")} == profiles.keys()
    for name, checks in profiles.items():
        expected = "".join(f"{checks[path]}  {path}\n" for path in sorted(checks))
        assert files[f"usr/lib/phone-suite/{name}"].decode() == expected
    center = files[shell + "controlcenter/PhoneSuiteControlCenter.qml"]
    assert b'focusKey: "cellular"' in center and b"content.compact" in center and b"content.wide" in center
    assert b"takesTouch: root.opened || root.pulling" in center and b"height: panel.takesTouch ?" in center
    assert b'"mobile.data": cellular' in files[shell + "controlcenter/PhoneSuiteControlCenterModules.qml"]
    assert b"Cellular.SignalIcon" in files[shell + "plugins/status/PhoneSuiteStatusCluster.qml"]
    assert f"pkgname = {edition}" in metadata
    assert f"pkgver = {version}-{pkgrel}" in metadata and f"arch = {arch}" in metadata
    assert files[f"usr/share/licenses/{edition}/components.lock"] == lock
    programs = {"contacts", "messages"}
    icons = {"messages": "messages", "contacts": "contacts"}
    if tablet:
        assert "conflict = phone-suite" in metadata
        assert not any(line.startswith("provides = phone=") for line in metadata)
        for dep in ("alsa-lib", "libpulse", "libsndfile", "webrtc-audio-processing-1"):
            assert f"depend = {dep}" not in metadata
        assert not any(re.search(r"/(?:org\.omarchy\.Phone|phone(?:\.|-|$))", path)
                       for path in files if "/phone-suite" not in path), files.keys()
        assert not any(files[p].startswith(b"\x7fELF") for p in files
                       if p not in {"usr/bin/contacts", "usr/bin/messages", "usr/lib/phone-suite/messages-agent"})
        assert matches_abi(files["usr/lib/phone-suite/messages-agent"], arch)
        services = {"messages-agent"}
    else:
        assert "conflict = phone-suite-tablet" in metadata
        assert "usr/lib/phone-suite/messages-agent" not in files
        programs.update(("phone", "phone-voice", "phone-recording"))
        icons["phone"] = "org.omarchy.Phone"
        services = {"phone-agent", "phone-voice"}
    assert {p for p in files if p.startswith("usr/bin/")} == {
        "usr/bin/" + name for name in programs | {"phone-suite-setup", "phone-suite-update"}}
    for name in programs:
        elf = files["usr/bin/" + name]
        assert matches_abi(elf, arch), name
    assert {Path(path).stem for path in files if path.startswith("usr/lib/systemd/user/")} == services
    for name in services:
        assert b"WantedBy=default.target" in files[f"usr/lib/systemd/user/{name}.service"]
    for app, icon in icons.items():
        assert f"\nIcon={icon}\n".encode() in files[f"usr/share/applications/{app}.desktop"]
        assert files[f"usr/share/icons/hicolor/scalable/apps/{icon}.svg"]
        for icon_set in ("papercraft", "arcade"):
            assert b"{{" in files[f"usr/share/omarchy/icons/{icon_set}/{icon}.svg.tpl"]
    setup = files["usr/bin/phone-suite-setup"]
    assert setup == (root / "packaging/device/phone-suite-setup").read_bytes()
    plugin = "usr/share/omarchy/shell/plugins/panels/cellular/"
    manifest = json.loads(files[plugin + "manifest.json"])
    assert manifest["id"] == "mobile.data" and manifest["entryPoints"]["barWidget"] == "SuiteWidget.qml"
    assert f"var tabletPackage = {json.dumps(tablet)}".encode() in files[plugin + "Devices.js"]
    assert files[plugin + "SuiteWidget.qml"] == (device / "SuiteWidget.qml").read_bytes()
    for name in ("SimPin.qml", "SimRequest.qml", "Standalone.qml", "Devices.js"):
        assert files[plugin + name]
    assert not any(p.endswith((".der", ".nvm", ".sqlite", ".py", ".pyc")) or "camera" in p for p in files)
    print(f"Verified {len(files) - 4} regular files and two import links for {edition} {version} on {arch}.")
    if image:
        print("No file conflicts with the supplied root.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--image", type=Path)
    parser.add_argument("--pkgrel", default="1", help="Exact Arch package release to expect")
    args = parser.parse_args()
    if args.image and not (args.image / "usr/share/omarchy/shell/shell.qml").is_file():
        parser.error("Specify an extracted Omarchy A image")
    check(args.package, args.image, args.pkgrel)
