"""Exercise the packaged shell selector on private copies of the supported desktops."""

import argparse
import runpy
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
suite = runpy.run_path(str(ROOT / "suite"))


def check(current, previous, work):
    payload = work / "package"
    desktop = payload / "usr/share/omarchy"
    lib = payload / "usr/lib/phone-suite"
    selector = payload / "var/lib/phone-suite-shell"
    selector.parent.mkdir(parents=True)
    generated = suite["integrated_shell"](current, work / "integration")
    suite["stage_surfaces"](generated, payload)
    # Use the packaged script with its absolute paths rooted in this test tree.
    script = (lib / "select-shell").read_text()
    for path in (desktop, lib, selector):
        script = script.replace("/" + path.relative_to(payload).as_posix(), shlex.quote(str(path)))
    runner = work / "select-shell"
    runner.write_text(script)

    def run(*args, expected=0):
        result = subprocess.run(["bash", runner, *args], timeout=5, text=True, capture_output=True)
        assert result.returncode == expected, (args, result.stdout, result.stderr)

    def expect(compatible):
        run()
        assert selector.is_symlink() == compatible
        run("--check", expected=0 if compatible else 1)
        if compatible:
            assert selector.resolve(strict=True) == lib / "imports"

    def install_stock(tree):
        for folder in ("controlcenter", "plugins/status"):
            src = tree / suite["SHELL"] / "shell" / folder
            dest = desktop / "shell" / folder
            for file in src.glob("*.qml"):
                shutil.copyfile(file, dest / file.name)

    # Check the previous revisions in the same order as components.lock.
    profiles = suite["manifest"]()["omarchy_a"]["compatible_shells"]
    cases = [(tree, lib / f"stock-{commit}.sha256")
             for tree, commit in zip(previous, profiles, strict=True)]
    previous_manifest = cases[0][1]
    for tree, manifest in [*cases, (current, lib / "stock.sha256")]:
        install_stock(tree)
        expect(True)
        for path in ("controlcenter/ControlCenter.qml", "controlcenter/ControlCenterModules.qml",
                     "plugins/status/StatusCluster.qml"):
            file = desktop / "shell" / path
            original = file.read_text()
            file.write_text(original.replace("import QtQuick\n", "import QtQuick 6.12\n", 1))
            expect(True)
            file.write_text(original + "// Unknown revision\n")
            expect(False)
            file.write_text(original)
            expect(True)
        extra = desktop / "shell/plugins/status/OtherType.qml"
        extra.touch()
        expect(False)
        extra.unlink()
        expect(True)
        rotation = desktop / "shell/plugins/status/RotationLock.qml"
        rotation.unlink()
        expect(False)
        install_stock(tree)
        expect(True)
        contents = manifest.read_text()
        manifest.write_text(contents.splitlines(keepends=True)[0])
        expect(False)
        manifest.write_text("")
        expect(False)
        manifest.unlink()
        expect(False)
        manifest.write_text(contents)
        expect(True)

    # Every installed file appears in one of these two manifests, but neither
    # manifest describes the entire desktop. Per-file matching would accept it.
    current_manifest = lib / "stock.sha256"
    original = current_manifest.read_text()
    for index, manifest in enumerate((previous_manifest, current_manifest)):
        lines = original.splitlines(keepends=True)
        lines[index] = "0" * 64 + lines[index][64:]
        manifest.write_text("".join(lines))
    expect(False)
    current_manifest.write_text(original)
    expect(True)
    run("--disable")
    assert not selector.is_symlink()
    expect(True)
    print("All shells and versioned imports passed. Unknown, partial and mixed sets fell back safely.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("current", type=Path)
    parser.add_argument("previous", type=Path, nargs="+", help="Older desktops in components.lock order")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.current.resolve(), [tree.resolve() for tree in args.previous], Path(tmp))
