#!/usr/bin/env python3
"""Integrate the mobile data controls with a local Omarchy A source tree."""
import argparse
import json
from pathlib import Path
import shutil
import sys
import tempfile

from devices import generate

SOURCE = Path(__file__).resolve().parent / "cellular"
MIGRATION = SOURCE.parent / "migrations/1797329567.sh"
MARKER = 'panels/cellular"'

WIFI_TILE_END = """            page: "omarchy.network"
            onActivated: root.toggleWifi()
          }
"""
BT_TILE_START = """          Tile {
            width: (content.width - root.gap) / 2
            glyph: bluetooth.icon !== "" ? bluetooth.icon : "󰂲\""""

PATCHES = {
    "plugins/status/StatusCluster.qml": [
        ('import "../panels/power" as Power\n',
         'import "../panels/power" as Power\nimport "../panels/cellular" as Cellular\n'),
        ("  Power.Status { id: battery }\n",
         "  Power.Status { id: battery }\n  Cellular.Status { id: cellular }\n"),
        ('"bluetooth", "network"]', '"bluetooth", "cellular", "network"]'),
        ('    { module: "network", glyph: network.icon, shown: network.icon !== "" },\n',
         '    { module: "cellular", glyph: cellular.icon, shown: cellular.icon !== "" },\n'
         '    { module: "network", glyph: network.icon, shown: network.icon !== "" },\n'),
        # Mobile data draws four bars and its technology instead of a glyph.
        ("      readonly property real iconWidth: glyph.implicitWidth\n",
         "      readonly property real iconWidth: signal.visible ? signal.width : glyph.implicitWidth\n"),
        ("        Text {\n          id: glyph\n          anchors.verticalCenter: parent.verticalCenter\n",
         """        Cellular.SignalIcon {
          id: signal
          anchors.verticalCenter: parent.verticalCenter
          visible: entry.modelData.module === "cellular"
          size: Math.round(root.glyphSize * 0.85)
          color: root.color
          fontFamily: Style.font.family
          bars: cellular.bars
          registered: cellular.registered
          technology: cellular.barLabel
        }
        Text {
          id: glyph
          visible: !signal.visible
          anchors.verticalCenter: parent.verticalCenter
"""),
    ],
    "controlcenter/ControlCenter.qml": [
        ('import "../plugins/panels/power/Model.js" as PowerModel\n',
         'import "../plugins/panels/power/Model.js" as PowerModel\n'
         'import "../plugins/panels/cellular" as CellularStatus\n'),
        ("  BluetoothStatus.Status { id: bluetooth }\n",
         "  BluetoothStatus.Status { id: bluetooth }\n  CellularStatus.Status { id: cellular }\n"),
        # Wi-Fi and mobile data side by side, Bluetooth below across the card.
        ("        // Wi-Fi and Bluetooth.\n        Row {\n",
         "        // Keep Wi-Fi and Bluetooth on one row when there is no modem.\n"
         "        Flow {\n          width: content.width\n"),
        (WIFI_TILE_END + BT_TILE_START,
         WIFI_TILE_END +
         """          Tile {
            width: (content.width - root.gap) / 2
            visible: cellular.hardware
            glyph: cellular.tileGlyph
            title: cellular.t("title")
            subtitle: cellular.statusText
            on: cellular.dataOn
            available: cellular.canChange
            focusKey: "cellular"
            page: "mobile.data"
            onActivated: cellular.toggleData()
          }
          Tile {
            width: cellular.hardware ? content.width : (content.width - root.gap) / 2
            glyph: bluetooth.icon !== "" ? bluetooth.icon : "󰂲\""""),
    ],
    "controlcenter/ControlCenterModules.qml": [
        ('import "../plugins/panels/monitor" as Monitor\n',
         'import "../plugins/panels/monitor" as Monitor\nimport "../plugins/panels/cellular" as Cellular\n'),
        ('"omarchy.bluetooth": bluetooth, "omarchy.power": power\n',
         '"omarchy.bluetooth": bluetooth, "omarchy.power": power,\n    "mobile.data": cellular\n'),
        ("""  OnDemandLoader {
    id: power
""", """  OnDemandLoader {
    id: cellular
    keepAlive: true
    sourceComponent: Cellular.Panel { host: pageHost; bar: pageHost; moduleName: "mobile.data" }
  }

  OnDemandLoader {
    id: power
"""),
    ],
}

LAYOUT = "config/omarchy/shell.json"
BUNDLE = "shell/plugins/panels/cellular"
ID = "mobile.data"


def layout(source):
    data = json.loads(source)
    sections = data["bar"]["layout"]
    if any(item.get("id") == ID for section in sections.values() for item in section):
        return source
    anchor = '        { "id": "omarchy.network" }'
    if source.count(anchor) != 1 or not any(item.get("id") == "omarchy.network" for item in sections["right"]):
        raise ValueError("Unrecognized default bar layout")
    return source.replace(anchor, '        { "id": "mobile.data" },\n' + anchor)


def plan(root):
    changes = {}
    for name, edits in PATCHES.items():
        path = root / "shell" / name
        text = path.read_text()
        if MARKER in text:
            # Upgrade a previously integrated tile without accepting partial patches.
            updated = text
            if name == "controlcenter/ControlCenter.qml":
                updated = text.replace("available: cellular.service && !cellular.voiceBusy\n"
                                       '            focusKey: "cellular"',
                                       'available: cellular.canChange\n            focusKey: "cellular"')
            if not all(updated.count(new) == 1 for _, new in edits):
                raise ValueError(f"{name} contains an incompatible or partial installation")
            if updated != text:
                changes[path] = updated
            continue
        for old, new in edits:
            if text.count(old) != 1:
                raise ValueError(f"{name} has changed upstream. No changes written.")
            text = text.replace(old, new)
        changes[path] = text
    path = root / LAYOUT
    updated = layout(path.read_text())
    if updated != path.read_text():
        changes[path] = updated
    return changes


def integrate(tree, check=False):
    root = tree.resolve() / "desktop/shell"
    target = root / BUNDLE
    changes = plan(root)
    migration = root / "migrations" / MIGRATION.name
    if migration.parent.is_symlink() or migration.is_symlink():
        raise ValueError("Refusing a redirected migration path")
    if migration.exists() and migration.read_bytes() != MIGRATION.read_bytes():
        raise ValueError("Another migration owns " + migration.name)
    if target.is_symlink() or any(p.is_symlink() for p in changes):
        raise ValueError("Refusing to replace a symbolic link")
    if target.exists() and (not (target / "manifest.json").is_file() or
                            json.loads((target / "manifest.json").read_text()).get("id") != ID):
        raise ValueError("Another panel already owns " + BUNDLE)
    # Prepare all sources and validate every board before editing the checkout.
    with tempfile.TemporaryDirectory(dir=target.parent, prefix=".mobile-data-") as tmp:
        stage = Path(tmp)
        shutil.copytree(SOURCE, stage / "new")
        generate(stage / "new/Devices.js")
        if check:
            return len(changes)
        saved = []
        created_migration = False
        old_bundle = stage / "old"
        try:
            for index, (path, content) in enumerate(changes.items()):
                backup = stage / str(index)
                shutil.copy2(path, backup)
                saved.append((path, backup))
                path.write_text(content)
            if not migration.exists():
                migration.parent.mkdir(exist_ok=True)
                with migration.open("xb") as stream:
                    created_migration = True
                    stream.write(MIGRATION.read_bytes())
            if target.exists():
                target.rename(old_bundle)
            (stage / "new").rename(target)
        except BaseException:
            if created_migration:
                migration.unlink(missing_ok=True)
            if old_bundle.exists() and not target.exists():
                old_bundle.rename(target)
            for path, backup in reversed(saved):
                shutil.copy2(backup, path)
            raise
    return len(changes)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Omarchy A source checkout")
    parser.add_argument("--check", action="store_true", help="Validate without applying changes")
    args = parser.parse_args()
    try:
        count = integrate(args.source, args.check)
    except (OSError, ValueError, KeyError) as error:
        sys.exit(str(error))
    print(f"Mobile data {'validated' if args.check else 'integrated'} ({count} shell files affected).")
