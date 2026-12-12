"""Integration checks on temporary shell sources and device profiles."""
import importlib.util
import json
from pathlib import Path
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

    def test_unknown_source_unchanged(self):
        self.cluster.write_text("// upstream changed")
        before = self.snapshot()
        with self.assertRaises(ValueError):
            panel.integrate(self.tree)
        self.assertEqual(self.snapshot(), before)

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
            self.assertEqual(index["apple," + board]["command"], "/usr/local/bin/cellular")
        for board in ["n61", "n71", "n71m", "d21"]:
            self.assertEqual(index["apple," + board]["status"], "/run/cellular/status.json")
            self.assertIsNone(index["apple," + board]["networks"])

    def test_invalid_capabilities(self):
        sample = {"command": "/usr/bin/cellular", "status": "/run/test/status.json", "networks": ["2g", "3g"]}
        devices.check(sample)
        for changes in ({"networks": ["5g"]}, {"networks": ["2g", "2g"]}, {"volte": True},
                        {"wifi_calling": "false"}, {"command": "/usr/../tmp/cmd"},
                        {"command": "echo"}, {"status": "/etc/passwd"}):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                devices.check({**sample, **changes})

    def test_language_parity(self):
        files = sorted((HERE / "cellular/i18n").glob("*.json"))
        self.assertEqual([file.stem for file in files], ["en", "tr"])
        en, tr = [json.loads(p.read_text()) for p in files]
        self.assertEqual(en.keys(), tr.keys())
        self.assertTrue(all(isinstance(v, str) and v for v in [*en.values(), *tr.values()]))


if __name__ == "__main__":
    unittest.main()
