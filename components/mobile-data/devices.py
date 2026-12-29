#!/usr/bin/env python3
"""Compile local board descriptions to a static map for Quickshell."""
import json
from pathlib import Path
import re
import sys
import tomllib

ROOT = Path(__file__).resolve().parent
RADIOS = ("2g", "3g", "4g")
OPTIONS = {"networks", "volte", "wifi_calling"}


def import_boards(orchard):
    """Add missing boards. Keep any local endpoint or capability decisions."""
    for source in sorted(orchard.glob("devices/*/device.toml")):
        board = tomllib.loads(source.read_text())
        device = board["device"]
        code = device["profile"]
        assert code == source.parent.name
        path = ROOT / "devices" / code / "modem.json"
        if path.is_file():
            continue
        provider = "external"
        if code in ("d101", "d111"):
            provider = "xmm7360"
        elif code in ("d201", "d211", "d221"):
            provider = "xmm7480"
        elif board.get("features", {}).get("cellular") == "none":
            provider = "none"
        item = {"name": device["name"], "compatible": device.get("dt_compatible", []),
                "provider": provider}
        path.parent.mkdir(exist_ok=True)
        path.write_text(json.dumps(item, indent=2, ensure_ascii=True) + "\n")


def check(config):
    networks = config["networks"]
    if networks is not None and (not isinstance(networks, list) or
                                 networks != [m for m in RADIOS if m in networks]):
        raise ValueError("Use a sorted subset of 2g, 3g and 4g or null")
    for flag in ("volte", "wifi_calling", "legacy_ims"):
        if config.get(flag) is not None and not isinstance(config[flag], bool):
            raise ValueError(f"Invalid capability {flag}")
    if config.get("volte") and networks is not None and "4g" not in networks:
        raise ValueError("VoLTE requires an LTE-capable device")
    if not {"command", "status", "legacy_status"}.intersection(config) and networks == []:
        return
    fields = {"command": "/usr/", "status": "/run/"}
    if "sim_socket" in config:
        fields["sim_socket"] = "/run/"
    if "legacy_status" in config:
        fields["legacy_status"] = "/run/"
    for field, prefix in fields.items():
        path = config.get(field)
        if (not isinstance(path, str) or not path.startswith(prefix) or
                not re.fullmatch(r"/[a-zA-Z0-9._/-]+", path) or ".." in Path(path).parts):
            raise ValueError(f"Invalid {field} path")


def catalog():
    providers = {p.stem: json.loads(p.read_text()) for p in sorted((ROOT / "providers").glob("*.json"))}
    result = {}
    for path in sorted((ROOT / "devices").glob("*/modem.json")):
        board = json.loads(path.read_text())
        if set(board) - {"compatible", "name", "provider", "limits"} or set(board.get("limits", {})) - OPTIONS:
            raise ValueError(f"Unknown field in {path}")
        config = {**providers[board["provider"]], **board.get("limits", {})}
        if board["name"].startswith("iPad "):
            config["tablet"] = True
            if "status" in config:
                config["sim_socket"] = "/run/cellular/control.sock"
        check(config)
        for key in board["compatible"]:
            if key in result or not re.fullmatch(r"apple,[a-z0-9-]+", key):
                raise ValueError(f"Invalid or duplicate compatible {key}")
            result[key] = config
    if not result:
        raise ValueError("No compatible devices")
    return result


def generate(target, tablet=False):
    # The known boards carry overrides, not an allowlist. Keep the executable
    # and the status path in the package even on boards added after its release.
    external = json.loads((ROOT / "providers/external.json").read_text())
    if tablet:
        external.update(tablet=True, sim_socket="/run/cellular/control.sock")
    check(external)
    # A board without an internal modem can still have an external one.
    overrides = {board: spec for board, spec in catalog().items()
                 if "status" in spec and spec != external}
    table = json.dumps(overrides, sort_keys=True, indent=2)
    target.write_text(".pragma library\n\n// Generated from devices/ and providers/ by devices.py.\n"
                      "var tabletPackage = " + json.dumps(tablet) + "\n\n"
                      "var boards = " + table + "\n\n"
                      "var external = " + json.dumps(external, sort_keys=True, indent=2) + "\n\n"
                      "function lookup(text) {\n"
                      "  const names = text.split('\\x00')\n"
                      "  for (const name of names) {\n"
                      "    if (Object.prototype.hasOwnProperty.call(boards, name)) return boards[name]\n"
                      "  }\n"
                      "  return external\n"
                      "}\n")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--import":
        import_boards(Path(sys.argv[2]))
    elif len(sys.argv) != 1:
        sys.exit("Usage: devices.py [--import ORCHARD_CHECKOUT]")
    generate(ROOT / "cellular/Devices.js")
