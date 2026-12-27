"""Exercise phone-suite-setup and the actual unprivileged Rust client in tests/check-setup."""
import json
from pathlib import Path
import socket
import subprocess
import time

BASE = Path("/run/cellular")
CAPS = {"networks": ["2g", "3g", "4g"], "volte": True, "wifi_calling": True, "sim_pin": True}
DEFAULTS = dict(hardware=True, modem=True, registered=True, sim_lock="ready", call="idle",
                busy="", data_wanted=False, data=False, ims_supported=True, ims="",
                ims_wifi=False, ims_volte=False, capabilities=CAPS)


def publish(state):
    new = BASE / "new"
    new.write_text(json.dumps(state))
    new.replace(BASE / "status.json")


def exercise(server, state, expected, summary, later=None):
    publish(state)
    seen = []
    process = subprocess.Popen(["phone-suite-setup"], stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True)
    try:
        deadline = time.monotonic() + 10
        ready = time.monotonic() + 1.5
        while process.poll() is None:
            assert time.monotonic() < deadline, "Setup did not finish"
            if later and time.monotonic() > ready:
                state.update(later)
                later = None
                publish(state)
            try:
                connection, _ = server.accept()
            except TimeoutError:
                continue
            with connection:
                assert not later, "Request to a modem that is still starting"
                connection.settimeout(2)
                line = connection.makefile("rb").readline(80).strip()
                seen.append(line)
                assert seen == expected[:len(seen)], "Unexpected or duplicate request"
                if line == b"data on":
                    state.update(data_wanted=True, data=True, modem=True, registered=True)
                    if "sim_lock" in state:
                        state.update(sim_lock="ready")
                elif line == b"ims volte on":
                    state.update(ims_volte=True, ims="volte")
                elif line == b"ims wifi on":
                    state.update(ims_wifi=True)
                else:
                    raise AssertionError("Unexpected modem command")
                publish(state)
                connection.sendall(b"ok\n")
        output = process.communicate(timeout=2)[0]
        assert process.returncode == 0 and seen == expected and summary in output, (seen, output)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=2)


if __name__ == "__main__":
    assert Path("/probe/isolated").exists() and not Path("/run/systemd").exists()
    BASE.mkdir()
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as server:
        server.bind(str(BASE / "control.sock"))
        server.listen(1)
        server.settimeout(0.1)
        wanted = [b"data on", b"ims volte on", b"ims wifi on"]
        live = DEFAULTS.copy()
        exercise(server, live, wanted, "VoLTE: registered")
        exercise(server, live, [], "Wi-Fi Calling: enabled, not registered")
        legacy = dict(DEFAULTS, capabilities={k: v for k, v in CAPS.items() if k != "sim_pin"})
        del legacy["sim_lock"]
        exercise(server, legacy, wanted, "Mobile data: connected")
        cold = dict(DEFAULTS, modem=False, sim_lock="unknown", registered=False)
        exercise(server, dict(cold), wanted, "Mobile data: connected")
        starting = dict(cold, modem_state="starting")
        exercise(server, starting, wanted, "Mobile data: connected",
                 later=dict(modem=True, modem_state="ready", sim_lock="ready", registered=True))
        exercise(server, dict(cold, modem_state="dead"), [], "Restart the phone")
        for lock in ("pin", "puk", "blocked", "absent"):
            exercise(server, dict(DEFAULTS, sim_lock=lock, registered=False), [], "Check the SIM")
        exercise(server, dict(DEFAULTS, call="active"), [], "Finish the current call")
        exercise(server, dict(DEFAULTS, ims_supported=False), [b"data on"], "VoLTE: unavailable")
        limited = dict(CAPS, networks=["2g", "3g"])
        exercise(server, dict(DEFAULTS, capabilities=limited), [b"data on", b"ims wifi on"], "VoLTE: unavailable")
        # A different package already owns the socket. Its unit has another
        # name and neither device has a local Intel provisioning profile.
        Path("/tmp/external-provider").touch()
        actions = Path("/tmp/service-actions")
        before = len(actions.read_text())
        for board in (b"apple,n61", b"apple,unlisted"):
            Path("/sys/firmware/devicetree/base/compatible").write_bytes(board + b"\0")
            exercise(server, DEFAULTS.copy(), wanted, "VoLTE: registered")
            voice = dict(DEFAULTS, capabilities=dict(CAPS, data=False, volte=False))
            exercise(server, voice.copy(), [b"ims wifi on"], "Mobile data: unavailable")
            del voice["data_wanted"]
            exercise(server, voice, [b"ims wifi on"], "Wi-Fi Calling: enabled")
            exercise(server, dict(DEFAULTS, capabilities={"data": False}), [], "Mobile data: unavailable")
        assert "sudo " not in actions.read_text()[before:]
        print("An independent service on iPhone 6 and an unlisted board needed no Intel setup.")
        print("Radio setup passed for all provider versions, cold start, dead modem, repeat setup, SIM locks, calls and limited IMS.")
