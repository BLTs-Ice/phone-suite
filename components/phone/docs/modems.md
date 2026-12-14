# Connecting a modem service

Phone, [Messages](https://github.com/BLTs-Ice/messages) and [Contacts](https://github.com/BLTs-Ice/contacts) share one user agent. It owns the history and message database. The provider is responsible for the modem, SIM, carrier registration, call signalling and any network media paths. The applications never need a SIM key, activation record or device firmware.

```text
Contacts ──→ Phone window ────────┐
    └──────→ Messages ────────────┼─ session D-Bus ─→ phone agent
                                  │                      │
           optional call audio ←──┘                  Modem adapter
                                                         │
                                       local cellular service → driver
```

## Use a service with compatible sockets

1. Start the provider for your hardware. Check its supported operations and set its socket permissions for the logged-in user.
2. Copy [external.json](../profiles/external.json) to `$XDG_CONFIG_HOME/phone/modem.json` (normally `~/.config/phone/modem.json`). Use the **paths published by the provider**. A system image can provide `/etc/xdg/phone/modem.json`. The user profile takes precedence.
3. Use `"audio": "external"` unless the device exposes the tested D211 duplex PCM and route controls. An external service supplies its own audio.
4. When idle, restart the user agent with `systemctl --user restart phone-agent.service`. Restart the optional audio service too if it was enabled.

| Field | Meaning |
| --- | --- |
| `control` | Absolute path of the required Unix stream command socket. |
| `events` | Optional subscription socket. Defaults to `control`. |
| `spool` | Optional incoming SMS directory. Omit it to disable file import. |
| `audio` | Defaults to `external`. Select `d211-pcm` only for compatible hardware. |
| `status` | Absolute path to the current call snapshot. Required by `d211-pcm`. |

Set `PHONE_MODEM_CONFIG` to an absolute file path to pin a profile. Invalid selections stop startup. With no profile, `PHONE_CELLULAR_SOCKET` selects a single socket and external audio. Set `PHONE_SPOOL` separately if that socket also supports file import. Use the same profile for both services.

### Intel package upgrades

The `cellular-intel` service uses `/run/cellular/control.sock` for commands and events, `/run/cellular/status.json` for call state and `/var/lib/cellular/incoming-sms` for incoming messages. Phone uses these paths by default. The automatic PCM adapter requires the D211 device tree and its baseband audio node. Other boards use external audio.

Old installations can still use `d211-cellular.service` until the new service is installed. If a system or user profile matches the old stock D211 profile exactly, Phone selects the new paths in memory after the upgrade. It preserves custom profiles and files selected with `PHONE_MODEM_CONFIG`. Update any paths in those files manually using [the D211 profile](../profiles/d211.json) as a reference. Restart the agent and optional audio service while idle. Phone never moves files between the two SMS directories.

An iPhone 6 port could provide these sockets through a service for its own modem. The example paths are illustrative. This project has no iPhone 6 hardware test or iPhone 6 kernel driver. A raw serial, QMI or WWAN node needs a provider translating its protocol.

## Command and event protocol

The [local adapter](../src/modem/cellularlink.cpp) opens one connection per command. Requests are UTF-8 lines terminated by LF. Reply with `ok`, `ok <result>` or `error: <reason>` and close the connection. Use short errors without private identifiers.

| Request | Effect |
| --- | --- |
| `dial <number>` | Start one outgoing call. |
| `answer` | Accept the ringing call. |
| `hang-up` | Decline or end the current call. |
| `dtmf <digits>` | Send the supplied phone keypad tones. |
| `sms-send <number> <base64>` | Submit a UTF-8 text encoded as Base64. Return `ok reference=1,2` for two submitted parts. |
| `sms-ack <record>` | Remove one imported spool record. |

The subscription starts with `events` and an `ok` line. Keep the connection open and send one JSON object per line. Re-publish active calls on subscription. Report a terminal event once per call. Reconnection does not replay dial requests.

```json
{"event":"call","id":7,"direction":"incoming","state":"incoming","number":"+12025550100"}
{"event":"call","id":7,"direction":"incoming","state":"active","number":"+12025550100"}
{"event":"call","id":7,"direction":"incoming","state":"ended","number":"+12025550100"}
{"event":"sms","record":"1001.json"}
```

Use `incoming` or `outgoing` for the direction. Supported states include `dialing`, `alerting`, `incoming`, `connecting`, `active`, `held`, `ending` and `ended`. The D211 audio adapter additionally checks the status file for a matching `call_id` and `call` state. It uses an independent subscription and never dials.

Write each SMS atomically to a private directory. Use a unique numeric filename with a `.json` suffix. The agent imports existing records on subscribe and acknowledges a file only after storage. Here is a single-part record with fictitious data.

```json
{"kind":"sms","time":1735689600,"sms":{"sender":"+12025550100","text":"Hello","time":"2025-01-01T00:00:00Z","alphabet":"gsm7","part":null}}
```

For multipart messages, `part` is an array of the reference, part count and one-based part index. The [store](../src/store.cpp) and [tests](../tests/agent_tests.cpp) cover delivery reports and duplicate imports.

## Add a different transport

Implement [Modem](../src/modem/modem.h) in `src/modem/`. Map the six typed operations, finish each request once and emit the connection, call and SMS signals. Wire the adapter into `runAgent` in [main.cpp](../src/main.cpp) and the `phone_modem` CMake target. Keep the agent, vCard files, SQLite schema and D-Bus contract unchanged. The optional D211 audio service has its own hardware gate. A different audio provider can implement the [voice control interface](../README.md#call-audio).

The tests use only temporary sockets and invented records. They cover a shared socket, separate command and event sockets, profile rejection, two-way call state and SMS, including the disabled spool case.
