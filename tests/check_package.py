"""Validate the staged archive without writing files to the host."""
from pathlib import Path, PurePosixPath
import json
import sys
import tarfile

locales = {"en", "tr", "de", "es-MX", "fr", "it", "pt", "ru"}
panel_locale_dir = "usr/share/omarchy/shell/plugins/panels/cellular/i18n"
source = Path(__file__).resolve().parents[1] / "components"
required = {
    "usr/bin/camera", "usr/bin/contacts", "usr/bin/messages", "usr/bin/phone", "usr/bin/phone-voice",
    "usr/lib/systemd/user/phone-agent.service", "usr/lib/systemd/user/phone-voice.service",
    "usr/share/omarchy/shell/plugins/panels/cellular/Devices.js",
    "usr/share/omarchy/shell/plugins/panels/cellular/BarSignal.qml",
    "usr/share/omarchy/shell/plugins/panels/cellular/Panel.qml",
    "usr/share/omarchy/shell/plugins/panels/cellular/Status.qml",
    *(f"{panel_locale_dir}/{code}.json" for code in locales),
    "usr/share/licenses/phone-suite/LICENSE.shell",
    "usr/share/licenses/phone-suite/LICENSE",
}
for app in ("camera", "contacts", "phone", "messages"):
    required.add(f"usr/share/applications/{app}.desktop")
    for icon_set in ("papercraft", "arcade"):
        required.add(f"usr/share/omarchy/icons/{icon_set}/{app}.svg.tpl")

with tarfile.open(sys.argv[1]) as archive:
    paths = set()
    for entry in archive.getmembers():
        path = PurePosixPath(entry.name)
        assert path.parts[0] == "phone-suite" and ".." not in path.parts, path
        assert entry.isfile() or entry.isdir(), path
        assert entry.uid == entry.gid == 0 and not entry.mode & 0o022, path
        assert entry.uname == entry.gname == "root", path
        if not entry.isfile():
            continue
        name = path.relative_to("phone-suite").as_posix()
        assert name not in paths, name
        paths.add(name)
        assert path.suffix not in {".sqlite", ".db", ".vcf", ".nvm", ".der", ".elf", ".log"}, name
        data = archive.extractfile(entry).read()
        if name.startswith(panel_locale_dir + "/"):
            expected = source / "mobile-data/cellular/i18n" / path.name
            assert data == expected.read_bytes(), name
        if name.startswith("usr/share/applications/") and path.stem in {"camera", "contacts", "phone", "messages"}:
            text = data.decode()
            for lang in locales - {"en"}:
                assert f"Name[{lang.split('-')[0]}]=" in text, (name, lang)
        if name.startswith("usr/bin/"):
            assert entry.mode & 0o111 and data.startswith(b"\x7fELF"), name
        if name.endswith("/shell.json"):
            assert "mobile.data" in json.dumps(json.loads(data)), name
        if name.endswith("/Devices.js"):
            assert b"apple,d211" in data and b"apple,n71" in data
    assert not required - paths, required - paths
    print(f"Checked {len(paths)} packaged files.")
