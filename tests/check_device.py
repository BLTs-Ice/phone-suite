"""Check the native pacman payload and optionally compare it with a clean image."""

import argparse
import json
from pathlib import Path, PurePosixPath
import subprocess
import tarfile


def check(package, image=None):
    root = Path(__file__).resolve().parents[1]
    lock = (root / "components.lock").read_bytes()
    version = json.loads(lock)["version"]
    assert package.name == f"phone-suite-{version}-1-aarch64.pkg.tar.zst"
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
                    if path.startswith("usr/bin/"):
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
    expected = "".join(f"{checksum}  {name}\n" for name, checksum in
                       json.loads(lock)["omarchy_a"]["files"].items() if name.endswith(".qml"))
    assert files["usr/lib/phone-suite/stock.sha256"].decode() == expected
    assert b'focusKey: "cellular"' in files[shell + "controlcenter/PhoneSuiteControlCenter.qml"]
    assert b'"mobile.data": cellular' in files[shell + "controlcenter/PhoneSuiteControlCenterModules.qml"]
    assert b"Cellular.SignalIcon" in files[shell + "plugins/status/PhoneSuiteStatusCluster.qml"]
    assert "pkgname = phone-suite" in metadata
    assert f"pkgver = {version}-1" in metadata and "arch = aarch64" in metadata
    assert files["usr/share/licenses/phone-suite/components.lock"] == lock
    assert files["usr/share/licenses/phone/whisper.cpp"]
    assert files["usr/share/licenses/phone/LICENSE.models"]
    assert not any(path.endswith(".bin") and "ggml-" in path for path in files)
    programs = {"contacts", "phone", "phone-voice", "phone-recording", "phone-transcribe", "messages"}
    assert {p for p in files if p.startswith("usr/bin/")} == {
        "usr/bin/" + name for name in programs | {"phone-suite-setup", "phone-suite-update", "phone-transcribe-agent"}}
    assert files["usr/bin/phone-transcribe-agent"] == (root / "components/phone/transcription/phone-transcribe-agent").read_bytes()
    for component in ("python", "ffmpeg"):
        assert f"depend = {component}" in metadata
    for name in programs:
        elf = files["usr/bin/" + name]
        assert elf.startswith(b"\x7fELF\x02\x01") and elf[18:20] == b"\xb7\x00", name
    for name in ("phone-agent", "phone-voice"):
        assert b"WantedBy=default.target" in files[f"usr/lib/systemd/user/{name}.service"]
    for app, icon in {"phone": "org.omarchy.Phone", "messages": "messages", "contacts": "contacts"}.items():
        assert f"\nIcon={icon}\n".encode() in files[f"usr/share/applications/{app}.desktop"]
        assert files[f"usr/share/icons/hicolor/scalable/apps/{icon}.svg"]
        for icon_set in ("papercraft", "arcade"):
            assert b"{{" in files[f"usr/share/omarchy/icons/{icon_set}/{icon}.svg.tpl"]
    setup = files["usr/bin/phone-suite-setup"]
    assert setup == (root / "packaging/device/phone-suite-setup").read_bytes()
    plugin = "usr/share/omarchy/shell/plugins/panels/cellular/"
    manifest = json.loads(files[plugin + "manifest.json"])
    assert manifest["id"] == "mobile.data" and manifest["entryPoints"]["barWidget"] == "SuiteWidget.qml"
    assert files[plugin + "SuiteWidget.qml"] == (device / "SuiteWidget.qml").read_bytes()
    for name in ("SimPin.qml", "SimRequest.qml", "Standalone.qml", "Devices.js"):
        assert files[plugin + name]
    assert not any(p.endswith((".der", ".nvm", ".sqlite", ".py", ".pyc")) or "camera" in p for p in files)
    print(f"Verified {len(files) - 4} regular files and two import links for {version} on aarch64.")
    if image:
        print("No file conflicts with the supplied root.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--image", type=Path)
    args = parser.parse_args()
    if args.image and not (args.image / "usr/share/omarchy/shell/shell.qml").is_file():
        parser.error("Specify an extracted Omarchy A image")
    check(args.package, args.image)
