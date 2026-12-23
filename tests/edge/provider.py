"""Simulate the local status file and control socket inside the test namespace."""
import json
from pathlib import Path
import socket

BASE = Path("/run/cellular")


def request(stream):
    stream.settimeout(5)
    with stream.makefile("rb") as source:
        line = source.readline(128)
    if not line.endswith(b"\n"):
        raise ValueError("Incomplete command")
    return line.strip()


def publish(status):
    temporary = BASE / "new"
    temporary.write_text(json.dumps(status))
    temporary.replace(BASE / "status.json")


def respond(stream, payload):
    stream.sendall(b"ok " + json.dumps(payload).encode() + b"\n")


def phonebook(server):
    # Run the packaged Rust client's page assembler against two simulated pages.
    token = "b" * 32
    for index, command in enumerate((b"sim contacts list", b"sim contacts next " + token.encode())):
        stream, _ = server.accept()
        with stream:
            assert request(stream) == command
            row = {"slot": 1 + 16 * index, "name": ("Işık", "Öykü")[index],
                   "number": f"+1202555016{index}", "emails": [f"demo{index}@example.org"],
                   "empty": False, "complete": True, "hidden": False, "extension": False}
            counts = {"scanned": 17, "used": 2, "free": 15} if index else {"scanned": 16, "next": token}
            respond(stream, {"total": 17, "contacts": [row], **counts})


def swap_and_unlock(server, subscriber, status):
    # All codes, tokens, and contacts in this isolated namespace are fixtures.
    subscriber.sendall(b'{"event":"sim","kind":"edge-out"}\n'
                       b'{"event":"sim","kind":"state","state":"absent"}\n'
                       b'{"event":"sim","kind":"edge-in"}\n'
                       b'{"event":"sim","kind":"state","state":"pin"}\n')
    status.update(sim_lock="pin", registered=False, rat="", bars=0)
    publish(status)
    token = "a" * 32
    stream, _ = server.accept()
    with stream:
        assert request(stream) == b"sim pin unlock"
        respond(stream, {"token": token, "state": "pin", "attempts": 3})
    stream, _ = server.accept()
    with stream:
        if request(stream) != b"sim pin unlock " + token.encode() + b" 0012":
            raise AssertionError("Invalid SIM confirmation")
        respond(stream, {"state": "ready", "accepted": True, "pending": False})
    status.update(sim_lock="ready", registered=True, rat="4G", bars=3)
    publish(status)
    subscriber.sendall(b'{"event":"sim","kind":"state","state":"ready"}\n')


def main():
    if not Path("/probe/isolated").is_file() or Path("/run/systemd").exists():
        raise RuntimeError("Run this test through tests/check-edge")
    BASE.mkdir()
    status = {
        "hardware": True, "modem": True, "modem_state": "ready", "registered": True, "call": "idle",
        "data": False, "data_wanted": False, "max": "4g", "rat": "4G", "bars": 3,
        "sim_lock": "ready", "sim_pin_enabled": True,
        "capabilities": {"networks": ["2g", "3g", "4g"], "volte": False, "wifi_calling": False,
                         "sim_pin": True, "sim_contacts": True},
    }
    publish(status)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as server:
        server.bind(str(BASE / "control.sock"))
        server.listen(3)
        server.settimeout(30)
        subscriber, _ = server.accept()
        with subscriber:
            assert request(subscriber) == b"events all"
            first = [{"event": "status", "status": status},
                     {"event": "sim", "kind": "snapshot", "state": "ready", "enabled": True},
                     {"event": "ready"}]
            subscriber.sendall(b"ok\n" + b"".join(json.dumps(event).encode() + b"\n" for event in first))
            (BASE / "subscribed").touch()
            phonebook(server)
            for expected in (b"data on", b"data off", b"max 3g", b"max 4g"):
                stream, _ = server.accept()
                with stream:
                    actual = request(stream)
                    assert actual == expected, expected
                    if actual.startswith(b"data"):
                        status["data"] = status["data_wanted"] = actual.endswith(b"on")
                    else:
                        status["max"] = actual.split()[1].decode()
                    publish(status)
                    print("Mock received", actual.decode(), flush=True)
                    stream.sendall(b"ok\n")
            swap_and_unlock(server, subscriber, status)
            (BASE / "done").touch()
            subscriber.settimeout(25)
            assert subscriber.recv(1) == b""
        # Check that repeated activation left no queued operation.
        server.settimeout(0.3)
        try:
            extra, _ = server.accept()
        except TimeoutError:
            return
        with extra:
            raise AssertionError("Unexpected operation after the last command")


if __name__ == "__main__":
    main()
