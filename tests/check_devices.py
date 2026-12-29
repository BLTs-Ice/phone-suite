"""Keep the standalone installer in sync with all phone and tablet profiles."""
import json
from pathlib import Path
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
installer = (root / "install.sh").read_text()
assert installer.rstrip().endswith('main "$@"')
definitions = installer.rsplit('main "$@"', 1)[0]
checks = 0


def check(expected, *properties, fallback=False):
    global checks
    with tempfile.TemporaryDirectory() as directory:
        tree = Path(directory)
        for key, data in properties:
            (tree / key).write_bytes(data.encode())
        before = [tree / "missing"] if fallback else []
        result = subprocess.run(["bash", "-eu", "-c", definitions + 'device_package "$@"',
                                 "device-test", *before, tree], capture_output=True, text=True, timeout=5)
        assert result.returncode == (0 if expected else 1), (properties, result.stderr)
        assert result.stdout.strip() == expected, (properties, result.stdout)
        assert not result.stderr, result.stderr
        checks += 1


boards = 0
for path in sorted((root / "components/mobile-data/devices").glob("*/modem.json")):
    profile = json.loads(path.read_text())
    device = profile["name"].split()[0]
    if device not in {"iPhone", "iPad"}:
        continue
    boards += 1
    package = "phone-suite-tablet" if device == "iPad" else "phone-suite"
    check(package, ("model", "Apple " + profile["name"] + "\0"))
    for board in set(profile["compatible"] + ["apple," + path.parent.name]):
        check(package, ("compatible", "apple,unknown\0" + board + "\0apple,soc\0"), fallback=True)

check("phone-suite-tablet", ("compatible", "apple,iPad99,1\0"))
check("phone-suite-tablet", ("model", "APPLE IPAD"))
check("phone-suite", ("model", "Apple iPhone"), ("compatible", "apple,unlisted\0"))
check("", ("compatible", "apple,t8015\0"))
check("")
assert boards >= 90
print(f"Verified {checks} installer choices across {boards} device profiles and fallback cases.")
