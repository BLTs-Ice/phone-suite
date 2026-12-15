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


def main():
    if not Path("/probe/isolated").is_file() or Path("/run/systemd").exists():
        raise RuntimeError("Run this test through tests/check-edge")
    BASE.mkdir()
    status = {
        "hardware": True, "modem": True, "registered": True, "call": "idle",
        "data": False, "data_wanted": False, "max": "4g", "rat": "4G", "bars": 3,
        "capabilities": {"networks": ["2g", "3g", "4g"], "volte": False, "wifi_calling": False},
    }
    publish(status)
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as server:
        server.bind(str(BASE / "control.sock"))
        server.listen(3)
        server.settimeout(30)
        subscriber, _ = server.accept()
        with subscriber:
            assert request(subscriber) == b"events"
            subscriber.sendall(b"ok\n")
            (BASE / "subscribed").touch()
            for expected in (b"data on", b"data off", b"max 3g", b"max 4g"):
                stream, _ = server.accept()
                with stream:
                    actual = request(stream)
                    assert actual == expected, (expected, actual)
                    if actual.startswith(b"data"):
                        status["data"] = status["data_wanted"] = actual.endswith(b"on")
                    else:
                        status["max"] = actual.split()[1].decode()
                    publish(status)
                    print("Mock received", actual.decode(), flush=True)
                    stream.sendall(b"ok\n")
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
