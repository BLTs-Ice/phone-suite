"""Integration checks on temporary shell sources and device profiles."""
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import devices

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("shell_patch", HERE / "shell-patch.py")
panel = importlib.util.module_from_spec(spec)
spec.loader.exec_module(panel)


class ShellPatchTest(unittest.TestCase):
    def setUp(self):
        self.tree = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.root = self.tree / "desktop/shell"
        self.bundle = self.root / panel.BUNDLE
        self.bundle.parent.mkdir(parents=True)
        for name, edits in panel.PATCHES.items():
            p = self.root / "shell" / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text("// packaged\n" + "\n".join(old for old, new in edits))
        self.layout = self.root / panel.LAYOUT
        self.layout.parent.mkdir(parents=True)
        self.layout.write_text('{"bar":{"layout":{"right":[\n        { "id": "omarchy.network" }\n]}}}')
        self.cluster = self.root / "shell/plugins/status/StatusCluster.qml"

    def snapshot(self):
        return {p: p.read_bytes() for p in self.tree.rglob("*") if p.is_file()}

    def test_dry_run(self):
        before = self.snapshot()
        self.assertEqual(panel.integrate(self.tree, check=True), 4)
        self.assertEqual(self.snapshot(), before)

    def test_integration_and_reinstall(self):
        self.assertEqual(panel.integrate(self.tree), 4)
        after = self.snapshot()
        self.assertEqual(panel.integrate(self.tree), 0)
        self.assertEqual(self.snapshot(), after)
        self.assertIn("Cellular.SignalIcon", self.cluster.read_text())
        items = json.loads(self.layout.read_text())["bar"]["layout"]["right"]
        self.assertEqual([item["id"] for item in items], [panel.ID, "omarchy.network"])
        data = json.loads((self.bundle / "manifest.json").read_text())
        self.assertEqual(data["id"], panel.ID)
        self.assertTrue((self.bundle / data["entryPoints"]["barWidget"]).is_file())
        self.assertIn("apple,d211", (self.bundle / "Devices.js").read_text())
        for catalog in (panel.SOURCE / "i18n").glob("*.json"):
            self.assertEqual((self.bundle / "i18n" / catalog.name).read_bytes(), catalog.read_bytes())

    def test_catalogs_are_complete(self):
        def shape(path):
            return {key: sorted(re.findall(r"%[0-9]", text))
                    for key, text in json.loads(path.read_text()).items()}

        folder = panel.SOURCE / "i18n"
        for catalog in folder.glob("*.json"):
            self.assertEqual(shape(catalog), shape(folder / "en.json"), catalog.name)

    def test_unknown_source_unchanged(self):
        self.cluster.write_text("// upstream changed")
        before = self.snapshot()
        with self.assertRaises(ValueError):
            panel.integrate(self.tree)
        self.assertEqual(self.snapshot(), before)

    def test_upgrade_preserves_edge_controls(self):
        center = self.root / "shell/controlcenter/ControlCenter.qml"
        center.write_text(center.read_text() + "\nfunction toggleNight() {}\n")
        panel.integrate(self.tree)
        expected = center.read_text()
        self.assertIn("function toggleNight()", expected)
        center.write_text(expected.replace("available: cellular.canChange",
                                          "available: cellular.service && !cellular.voiceBusy"))
        self.assertEqual(panel.integrate(self.tree), 1)
        self.assertEqual(center.read_text(), expected)

    def test_migration_collision_unchanged(self):
        dest = self.root / "migrations" / panel.MIGRATION.name
        dest.parent.mkdir()
        dest.write_text("different migration")
        before = self.snapshot()
        with self.assertRaises(ValueError):
            panel.integrate(self.tree)
        self.assertEqual(self.snapshot(), before)

    def test_existing_profile(self):
        panel.integrate(self.tree)
        migration = self.root / "migrations" / panel.MIGRATION.name
        config = self.tree / ".config/omarchy-ipad/shell.json"
        config.parent.mkdir(parents=True)
        def migrate():
            subprocess.run(["bash", str(migration)], check=True, timeout=5,
                           env={**os.environ, "HOME": str(self.tree)}, stdout=subprocess.DEVNULL)
        profile = {"bar":{"layout":{"left":[{"id":"clock"}, {"id":"omarchy.network"}],
                                     "right":[{"id":"custom","label":"Özel"}]}}, "home":{"dock":["foot"]}}
        config.write_text(json.dumps(profile))
        migrate()
        profile["bar"]["layout"]["left"].insert(1, {"id":panel.ID})
        self.assertEqual(json.loads(config.read_text()), profile)
        for value in (profile, {"disabledPlugins":[panel.ID], "bar":{"layout":{
                "right":[{"id":"omarchy.network"}]}}}, {"bar":{"layout":{"right":[]}}}):
            text = json.dumps(value)
            config.write_text(text)
            migrate()
            self.assertEqual(config.read_text(), text)
        config.write_text("invalid")
        migrate()
        self.assertEqual(config.read_text(), "invalid")

    def test_partial_source_unchanged(self):
        panel.integrate(self.tree)
        self.cluster.write_text(self.cluster.read_text().replace("Cellular.SignalIcon", "OldWidget"))
        before = self.snapshot()
        with self.assertRaises(ValueError):
            panel.integrate(self.tree)
        self.assertEqual(self.snapshot(), before)

    def test_foreign_panel_preserved(self):
        self.bundle.mkdir()
        (self.bundle / "note").write_text("unrelated")
        before = self.snapshot()
        with self.assertRaises(ValueError):
            panel.integrate(self.tree)
        self.assertEqual(self.snapshot(), before)

    def test_write_failure_rolls_back(self):
        before = self.snapshot()
        with patch.object(Path, "rename", side_effect=OSError("cannot install")):
            with self.assertRaises(OSError):
                panel.integrate(self.tree)
        self.assertEqual(self.snapshot(), before)


class DeviceTest(unittest.TestCase):
    def test_provider_selection(self):
        index = devices.catalog()
        for board in ["d201", "d211", "d221"]:
            profile = index["apple," + board]
            self.assertEqual(profile["command"], "/usr/bin/cellular")
            self.assertEqual(profile["status"], "/run/cellular/status.json")
            self.assertEqual(profile["legacy_status"], "/run/d211-cellular/status.json")
        for board in ["d101", "d111"]:
            profile = index["apple," + board]
            self.assertEqual(profile["sim_socket"], "/run/cellular/control.sock")
            self.assertEqual(profile["command"], "/usr/bin/cellular")
            self.assertEqual(profile["status"], "/run/cellular/status.json")
            self.assertNotIn("legacy_status", profile)
            self.assertNotIn("legacy_ims", profile)
        for board in ["n61", "n71", "n71m", "d21", "n841"]:
            self.assertNotIn("sim_socket", index["apple," + board])
            self.assertEqual(index["apple," + board]["status"], "/run/cellular/status.json")
            self.assertIsNone(index["apple," + board]["networks"])
            self.assertNotIn("legacy_status", index["apple," + board])

    def test_tablet_profiles_and_old_phones(self):
        index = devices.catalog()
        for key in ("apple,j2aap", "apple,p107ap", "apple,j72", "apple,j418", "apple,j421"):
            self.assertTrue(index[key]["tablet"])
            self.assertEqual(index[key]["sim_socket"], "/run/cellular/control.sock")
        for key in ("apple,n94ap", "apple,n41ap", "apple,n49ap", "apple,d211"):
            self.assertNotIn("tablet", index[key])

    def test_invalid_capabilities(self):
        sample = {"command": "/usr/bin/cellular", "status": "/run/test/status.json", "networks": ["2g", "3g"]}
        devices.check(sample)
        with self.assertRaises(ValueError):
            devices.check({"networks": [], "legacy_status": "/run/hidden/status.json"})
        for changes in ({"networks": ["5g"]}, {"networks": ["2g", "2g"]}, {"volte": True},
                        {"wifi_calling": "false"}, {"command": "/usr/../tmp/cmd"},
                        {"command": "echo"}, {"status": "/etc/passwd"},
                        {"legacy_status": "/etc/passwd"}, {"legacy_status": "/run/../etc/passwd"}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                devices.check({**sample, **changes})


class TranslationTest(unittest.TestCase):
    def test_language_parity(self):
        def unique(pairs):
            self.assertEqual(len(pairs), len(dict(pairs)), "Duplicate translation key")
            return dict(pairs)

        def placeholders(text):
            # The percent sign can precede the value in Turkish.
            return sorted(re.findall(r"%[0-9]+|%", text))

        catalogs = {p.stem: json.loads(p.read_text(), object_pairs_hook=unique)
                    for p in (panel.SOURCE / "i18n").glob("*.json")}
        self.assertEqual(set(catalogs), {"de", "en", "es-MX", "fr", "it", "pt", "ru", "tr"})
        self.assertEqual(len({c["title"] for c in catalogs.values()}), len(catalogs))
        english = catalogs["en"]
        for code, catalog in catalogs.items():
            with self.subTest(code=code):
                self.assertEqual(english.keys(), catalog.keys())
                for key, value in catalog.items():
                    self.assertIsInstance(value, str, key)
                    self.assertTrue(value.strip(), key)
                    self.assertEqual(placeholders(value), placeholders(english[key]), key)


if __name__ == "__main__":
    unittest.main()
