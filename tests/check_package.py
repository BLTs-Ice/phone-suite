"""Validate the staged archive without writing files to the host."""
from pathlib import Path, PurePosixPath
import json
import sys
import tarfile

locales = {"en", "tr", "de", "es-MX", "fr", "it", "pt", "ru"}
panel_locale_dir = "usr/share/omarchy/shell/plugins/panels/cellular/i18n"
source = Path(__file__).resolve().parents[1] / "components"
panel = panel_locale_dir.removesuffix("/i18n")
shell = "usr/share/omarchy/shell"
layout_paths = {
    "etc/skel/.config/omarchy-ipad/shell.json",
    "usr/share/omarchy/config/omarchy-ipad/shell.json",
    "usr/share/omarchy/config/omarchy/shell.json",
}
migration = "1797329567.sh"
marker = f"etc/skel/.local/state/omarchy/migrations/{migration}"
migration_path = f"usr/share/omarchy/migrations/{migration}"
panel_required = {
    *layout_paths, marker, migration_path,
    f"{shell}/plugins/status/StatusCluster.qml",
    f"{shell}/controlcenter/ControlCenter.qml",
    f"{shell}/controlcenter/ControlCenterModules.qml",
    *(f"{panel}/{f}" for f in ("Devices.js", "BarSignal.qml", "Panel.qml", "Status.qml", "SignalIcon.qml",
                               "SimPin.qml", "SimRequest.qml", "manifest.json")),
    *(f"{panel_locale_dir}/{code}.json" for code in locales),
}
dbus = {f"usr/share/dbus-1/services/org.omarchy.{app.title()}App.service": app
        for app in ("contacts", "messages", "phone")}
required = {
    *panel_required, *dbus, "usr/share/phone/profiles/d211.json",
    "usr/bin/contacts", "usr/bin/messages", "usr/bin/phone", "usr/bin/phone-voice", "usr/bin/phone-recording",
    "usr/bin/phone-transcribe", "usr/bin/phone-transcribe-agent",
    "usr/share/licenses/phone/whisper.cpp", "usr/share/licenses/phone/LICENSE.models",
    "usr/lib/systemd/user/phone-agent.service", "usr/lib/systemd/user/phone-voice.service",
    "usr/share/licenses/phone-suite/components.lock",
    "usr/share/licenses/phone-suite/LICENSE.shell",
    "usr/share/licenses/phone-suite/LICENSE",
}
icons = {"phone": "org.omarchy.Phone", "messages": "messages", "contacts": "contacts"}
for app in dbus.values():
    required.add(f"usr/share/applications/{app}.desktop")
    required.add(f"usr/share/icons/hicolor/scalable/apps/{icons[app]}.svg")
    for icon_set in ("papercraft", "arcade"):
        required.add(f"usr/share/omarchy/icons/{icon_set}/{icons[app]}.svg.tpl")

shared = {}
with tarfile.open(sys.argv[1]) as archive:
    paths = set()
    for entry in archive.getmembers():
        path = PurePosixPath(entry.name)
        assert path.parts[0] == "phone-suite" and ".." not in path.parts, path
        assert entry.isfile() or entry.isdir(), path
        assert entry.uid == entry.gid == 0 and not entry.mode & 0o022, path
        assert entry.uname == entry.gname == "root", path
        assert not any(part.split(".")[0] == "camera" for part in path.parts), path
        if not entry.isfile():
            continue
        name = path.relative_to("phone-suite").as_posix()
        assert name not in paths, name
        paths.add(name)
        assert path.suffix not in {".sqlite", ".db", ".vcf", ".nvm", ".der", ".elf", ".log"}, name
        data = archive.extractfile(entry).read()
        if name in panel_required:
            shared[name] = data
        if name.startswith(panel + "/") and not name.endswith("Devices.js"):
            expected = source / "mobile-data/cellular" / name.removeprefix(panel + "/")
            assert data == expected.read_bytes(), name
        if name.endswith("components.lock"):
            assert data == (source.parent / "components.lock").read_bytes()
            assert set(json.loads(data)["components"]) == {*dbus.values(), "mobile-data"}
        if name in dbus:
            program = dbus[name]
            assert f"Name=org.omarchy.{program.title()}App" in data.decode().splitlines(), name
            assert f"Exec=/usr/bin/env QT_QUICK_BACKEND=software /usr/bin/{program}" in data.decode().splitlines(), name
        if name.endswith("/phone-agent.service"):
            assert "ExecStart=/usr/bin/phone agent" in data.decode().splitlines()
        if name.endswith("/phone-voice.service"):
            assert "ExecStart=/usr/bin/phone-voice" in data.decode().splitlines()
        if name.endswith("/profiles/d211.json"):
            profile = json.loads(data)
            assert profile["control"] == "/run/cellular/control.sock"
            assert profile["status"] == "/run/cellular/status.json"
            assert profile["spool"] == "/var/lib/cellular/incoming-sms"
        assert ".wants/" not in name and not name.startswith(("var/", "run/", "etc/cellular/")), name
        if name.startswith("usr/share/applications/"):
            assert path.name in {f"{app}.desktop" for app in dbus.values()}, name
            text = data.decode()
            assert f"Icon={icons[path.stem]}" in text.splitlines(), name
            for lang in locales - {"en"}:
                assert f"Name[{lang.split('-')[0]}]=" in text, (name, lang)
        if name == "usr/bin/phone-transcribe-agent":
            assert entry.mode & 0o111 and data == (source / "phone/transcription/phone-transcribe-agent").read_bytes()
        elif name.startswith("usr/bin/"):
            assert path.name in {*dbus.values(), "phone-voice", "phone-recording", "phone-transcribe"}, name
            assert entry.mode & 0o111 and data.startswith(b"\x7fELF"), name
        if name.endswith("/Devices.js"):
            boards = json.loads(data.split(b"var boards = ", 1)[1].split(b"\n\n", 1)[0])
            external = json.loads(data.split(b"var external = ", 1)[1].split(b"\n\n", 1)[0])
            assert external == json.loads((source / "mobile-data/providers/external.json").read_bytes())
            assert b"return external" in data and "sim_socket" not in external
            for board in ("apple,n61", "apple,n71", "apple,unlisted"):
                assert boards.get(board, external) == external
            for profile in (external, boards["apple,d211"]):
                assert profile["status"] == "/run/cellular/status.json"
                assert profile["command"] == "/usr/bin/cellular"
            assert boards["apple,d211"]["sim_socket"] == "/run/cellular/control.sock"
    assert not required - paths, required - paths
    layouts = {shared[key] for key in layout_paths}
    assert len(layouts) == 1
    layout = json.loads(layouts.pop())["bar"]["layout"]
    ids = [w["id"] for w in layout["right"]]
    assert sum(w["id"] == "mobile.data" for section in layout.values() for w in section) == 1
    assert ids.index("mobile.data") + 1 == ids.index("omarchy.network")
    assert shared[marker] == b""
    assert shared[migration_path] == (source / "mobile-data/migrations" / migration).read_bytes()
    assert json.loads(shared[f"{panel}/manifest.json"])["id"] == "mobile.data"
    control = shared[f"{shell}/controlcenter/ControlCenter.qml"]
    assert control.count(b'page: "mobile.data"') == 1
    assert all(fragment in control for fragment in (b"cellular.canChange", b"omarchy.nightlight", b"toggleFocus"))
    assert b'"mobile.data": cellular' in shared[f"{shell}/controlcenter/ControlCenterModules.qml"]
    assert b"cellular.barLabel" in shared[f"{shell}/plugins/status/StatusCluster.qml"]
    print(f"Checked {len(paths)} packaged files.")

if len(sys.argv) == 3:
    with tarfile.open(sys.argv[2]) as archive:
        allowed = dict(shared)
        for file in ("LICENSE", "LICENSE.shell", "components.lock"):
            allowed[f"usr/share/licenses/mobile-data/{file}"] = (source.parent / file).read_bytes()
        for entry in archive:
            path = PurePosixPath(entry.name)
            assert path.parts[0] == "mobile-data" and ".." not in path.parts, path
            assert entry.uid == entry.gid == 0 and not entry.mode & 0o022
            if entry.isdir():
                continue
            name = path.relative_to("mobile-data").as_posix()
            assert entry.isfile() and name in allowed, name
            assert archive.extractfile(entry).read() == allowed.pop(name), name
        assert not allowed, sorted(allowed)
        print(f"Matched {len(shared)} standalone Mobile Data files against Phone Suite.")
