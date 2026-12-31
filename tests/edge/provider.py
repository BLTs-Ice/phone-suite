"""Simulate the local status file and control socket inside the test namespace."""
import json
import os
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


def calls_and_messages(server, subscriber, status):
    # The real session agent talks only to this synthetic provider.
    def command(expected, result=None):
        stream, _ = server.accept()
        with stream:
            assert request(stream) == b"json " + expected, expected
            stream.sendall(json.dumps({"ok": True, "result": result}).encode() + b"\n")

    def event(kind, **values):
        subscriber.sendall(json.dumps({"event": kind, **values}).encode() + b"\n")

    number = "+12025550165"
    if os.environ.get("SUITE_TEST_TABLET") == "1":
        # An unsolicited call must not bring up a dialler or create a call log.
        event("call", number=number, direction="incoming", id=17, state="incoming", bearer="volte")
        event("call", number=number, direction="incoming", id=17, state="ended")
    else:
        command(b"dial +12025550165")
        status.update(call="active", call_id=17, ims_call="volte")
        publish(status)
        event("call", number=number, direction="outgoing", id=17, state="active", bearer="volte")
        command(b"hang-up 17")
        status.update(call="idle", call_id=None, ims_call="")
        publish(status)
        event("call", number=number, direction="outgoing", id=17, state="ended")
    command(b"sms-send +12025550165 aGVsbG8=", {"reference": [7]})
    event("sms", record="42.json")
    command(b"sms-read 42.json", {
        "kind": "sms", "time": 1796979545,
        "sms": {"sender": number, "text": "received", "alphabet": "gsm7", "part": None,
                "time": "2026-12-11T10:00:00+03:00"},
    })
    command(b"sms-ack 42.json")
    (BASE / "messages-checked").touch()


def swap_and_unlock(server, subscriber, status):
    # All codes, tokens, and contacts in this isolated namespace are fixtures.
    subscriber.sendall(b'{"event":"sim","kind":"edge-out"}\n'
                       b'{"event":"sim","kind":"state","state":"absent"}\n'
                       b'{"event":"sim","kind":"edge-in"}\n'
                       b'{"event":"sim","kind":"state","state":"pin"}\n')
    status.update(sim_lock="pin", registered=False, rat="", bars=0)
    publish(status)
    # Opening SIM settings requests a token, in Phone or in the tablet panel.
    stream, _ = server.accept()
    with stream:
        assert request(stream) == b"sim pin unlock"
        respond(stream, {"token": "a" * 32, "state": "pin", "attempts": 3})
    # Nobody types here. The card is unlocked elsewhere, and Phone must not
    # send anything more. Its own tests cover the code itself.
    status.update(sim_lock="ready", registered=True, rat="4G", bars=3, network_name="Next Mobile")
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
        "ims_supported": True, "ims_volte": False, "ims_wifi": False,
        "capabilities": {"networks": ["2g", "3g", "4g"], "volte": True, "wifi_calling": True,
                         "calls": True, "sms": True, "data": True,
                         "sim_pin": True, "sim_contacts": True},
    }
    external = os.environ.get("SUITE_TEST_EXTERNAL") == "1"
    if external:
        status["capabilities"]["sim_contacts"] = False
    if external or os.environ.get("SUITE_TEST_BOARD") != "d211":
        status["network_name"] = "Example Mobile"
    else:
        status["network_revision"] = 1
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
            if not external:
                phonebook(server)
            calls_and_messages(server, subscriber, status)
            if "network_name" not in status:
                # The first lookup can finish after the page has opened.
                stream, _ = server.accept()
                with stream:
                    assert request(stream) == b"network"
                    respond(stream, {"revision": 1, "name": None})
                status.update(network_revision=2, ims="wificalling")
                publish(status)
                stream, _ = server.accept()
                with stream:
                    assert request(stream) == b"network"
                    respond(stream, {"revision": 2, "name": "Example Mobile"})
            requests = [b"data on", b"data off", b"max 3g", b"max 4g"]
            if os.environ.get("SUITE_TEST_TABLET") != "1":
                requests.extend([b"ims volte on", b"ims wifi on"])
            for expected in requests:
                stream, _ = server.accept()
                with stream:
                    actual = request(stream)
                    assert actual == expected, expected
                    if actual.startswith(b"data"):
                        status["data"] = status["data_wanted"] = actual.endswith(b"on")
                    elif actual.startswith(b"ims"):
                        status["ims_" + actual.split()[1].decode()] = True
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
