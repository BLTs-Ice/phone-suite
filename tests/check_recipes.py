"""Test local Orchard recipes without building packages or using the network."""
import hashlib
import json
from pathlib import Path
import subprocess
import tarfile
import tempfile

root = Path(__file__).resolve().parents[1]
pins = json.loads((root / "components.lock").read_text())
version = pins["version"]
apps = {"contacts", "messages", "phone"}
assert set(pins["components"]) == apps | {"mobile-data"}


def recipes(directory, *, expected=0, mask=0o022):
    result = subprocess.run([root / "suite", "recipes", directory], umask=mask,
                            text=True, capture_output=True, timeout=30)
    assert result.returncode == expected, result.stdout + result.stderr
    return result.stderr


def snapshot(directory):
    return {p.relative_to(directory): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in directory.rglob("*") if p.is_file()}


with tempfile.TemporaryDirectory() as tmp:
    first = Path(tmp) / "packages"
    second = Path(tmp) / "repeat"
    recipes(first)
    recipes(second, mask=0o077)
    before = snapshot(first)
    assert snapshot(second) == before
    assert {d.name for d in first.iterdir()} == apps
    for app in apps:
        recipe = first / app
        meta = json.loads((recipe / "source.json").read_text())
        assert meta["version"] == version
        assert meta["commit"] == pins["components"][app]["commit"]
        assert meta["file"] == f"{app}-{version}.tar.gz"
        assert meta["sha256"] == before[Path(app) / meta["file"]]
        build = (recipe / "arch/PKGBUILD").read_text()
        assert meta["sha256"] in build and meta["commit"] in build
        assert f"pkgname={app}\n" in build and f"pkgver={version}\n" in build
        assert "@" not in build and "tests/check-install" in build
        assert f"-D{app.upper()}_DBUS_SOFTWARE=ON" in build
        assert "\ninstall=$pkgname.install\n" in build
        assert ("-DPHONE_BUILD_TRANSCRIPTION=ON" in build) == (app == "phone")
        if app == "phone":
            pin = json.loads((root / "components/phone/transcription/whisper.json").read_text())
            assert pin["sha256"] in build and pin["url"] in build
            assert "-DPHONE_WHISPER_ARCHIVE=" in build and "noextract=" in build
        subprocess.run(["bash", "-n", recipe / "arch/PKGBUILD"], check=True, timeout=5)
        source = root / "components" / app
        scriptlet = f"{app}.install"
        assert (recipe / "arch" / scriptlet).read_bytes() == (source / "packaging" / scriptlet).read_bytes()
        files = {p.relative_to(source) for p in source.rglob("*")
                 if p.is_file() and "__pycache__" not in p.parts}
        with tarfile.open(recipe / meta["file"]) as archive:
            for entry in archive:
                name = Path(entry.name).relative_to(f"{app}-{version}")
                assert ".." not in name.parts and (entry.isfile() or entry.isdir())
                assert entry.uid == entry.gid == entry.mtime == 0
                if entry.isdir():
                    continue
                files.remove(name)
                assert archive.extractfile(entry).read() == (source / name).read_bytes()
                assert bool(entry.mode & 0o111) == bool((source / name).stat().st_mode & 0o111)
        assert not files, files
    assert "already contains" in recipes(first, expected=1)
    assert snapshot(first) == before
    blocked = Path(tmp) / "blocked"
    blocked.mkdir()
    (blocked / "phone").symlink_to(Path(tmp) / "missing")
    assert "already contains" in recipes(blocked, expected=1)
    assert list(blocked.iterdir()) == [blocked / "phone"]
    assert not (Path(tmp) / "missing").exists()
    print("Verified three deterministic local recipes, source hashes and overwrite protection.")
