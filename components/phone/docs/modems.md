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

For automatic setup on any board, expose the shared Unix stream socket `/run/cellular/control.sock` and atomically publish `/run/cellular/status.json`. Phone uses these paths by default. A new port supplies its own audio. No user profile or Intel package is required for this interface. See the [Mobile Data contract](https://github.com/BLTs-Ice/mobile-data#provider-contract) for the panel's command line and status fields.

Declare outgoing calls and SMS submission separately in the status file and the status event. A data-only service should set both to `false`. The agent checks them again before issuing requests, so a different client cannot bypass a disabled button. A change leaves incoming messages, existing calls and local history accessible.

```json
{"event":"status","status":{"modem_state":"ready","capabilities":{"calls":false,"sms":true}}}
```

Both fields are optional for older providers that already implement both operations. When present, each needs the boolean value `true` to enable the feature. Use a complete capability object on each update.

### National dialling

A provider that handles national numbers sets `capabilities.national_dialing` to
`true`. Phone passes the user's digits through. The same applies to older
providers that omit this flag.

To ask the agent to expand national numbers for an international-only modem,
set the flag to `false` and send the SIM's two-letter home region on every
ready SIM snapshot and state change. For a German SIM, send both events below.

```json
{"event":"status","status":{"modem_state":"ready","capabilities":{"calls":true,"national_dialing":false}}}
{"event":"sim","kind":"snapshot","state":"ready","home_country":"DE"}
```

Use the home subscription even when roaming. Omit the region if it is
uncertain. Keep subscriber identifiers private. The agent forgets the
region on a SIM change or disconnect. With this home region,
`030123456` then becomes `+4930123456`. Explicit international numbers,
access prefixes, short numbers, service codes and unrecognised input keep
their dialled digits. Without regional data, Phone passes
the original digits to the provider.

### Other socket locations

1. Start the provider for your hardware. Check its supported operations and set its socket permissions for the logged-in user.
2. Copy [external.json](../profiles/external.json) to `$XDG_CONFIG_HOME/phone/modem.json` (normally `~/.config/phone/modem.json`). Use the **paths published by the provider**. A system image can provide `/etc/xdg/phone/modem.json`. The user profile takes precedence.
3. Use `"audio": "external"` unless the device exposes the tested D211 duplex PCM and route controls. An external service supplies its own audio.
4. When idle, restart the user agent with `systemctl --user restart phone-agent.service`. Restart the optional audio service too if it was enabled.

| Field | Meaning |
| --- | --- |
| `control` | Absolute path of the required Unix stream command socket. |
| `events` | Optional subscription socket. Defaults to `control`. |
| `spool` | Incoming SMS directory of an older service. It is not read if the service knows `events all`. |
| `audio` | Defaults to `external`. Select `d211-pcm` only for compatible hardware. |
| `status` | Absolute path to the status file of an older service, for the SIM and the bearer of a call. Required by `d211-pcm`. |

Set `PHONE_MODEM_CONFIG` to an absolute file path to pin a profile. Invalid selections stop startup. With no profile, `PHONE_CELLULAR_SOCKET` selects a single socket and external audio. Set `PHONE_SPOOL` separately if that socket also supports file import. Use the same profile for both services.

### Intel package upgrades

The `cellular-intel` service uses `/run/cellular/control.sock` for commands and events, `/run/cellular/status.json` for call state and `/var/lib/cellular/incoming-sms` for incoming messages. Phone uses these paths by default. The automatic PCM adapter requires the D211 device tree and its baseband audio node. Other boards use external audio.

Old installations can still use `d211-cellular.service` until the new service is installed. If a system or user profile matches the old stock D211 profile exactly, Phone selects the new paths in memory after the upgrade. It preserves custom profiles and files selected with `PHONE_MODEM_CONFIG`. Update any paths in those files manually using [the D211 profile](../profiles/d211.json) as a reference. Restart the agent and optional audio service while idle. Phone never moves files between the two SMS directories.

An iPhone 6 port can offer the same interface through a service for its own modem. This project has no iPhone 6 hardware test or iPhone 6 kernel driver. A raw serial, QMI or WWAN node needs a provider translating its protocol.

## Command and event protocol

The contract is the section "Writing a phone app" in the [integration guide](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md) of the cellular service. This is the part that Phone uses. Everything here works with commit `a7f40b9` of the service. Phone also works with older versions, back to `8989e14`, in the [older form](#older-services).

The [local adapter](../src/modem/cellularlink.cpp) opens one connection per command. Requests are UTF-8 lines terminated by LF. Phone puts the word `json` in front. Reply with `{"ok":true,"result":...}` or `{"ok":false,"code":"no_call","message":"..."}` and close the connection. Phone translates the codes that it knows and shows the message of any other, so use short messages without private identifiers. If the connection closes without a reply, Phone tells the user that the outcome is unknown and never repeats the request.

| Request | Effect |
| --- | --- |
| `dial <number>` | Start one outgoing call. |
| `answer` | Accept the ringing call. |
| `hang-up <id>` | Decline or end this call. Without an ID, the most urgent one. |
| `dtmf <digits>` | Send the supplied phone keypad tones. |
| `sms-send <number> <base64>` | Submit a UTF-8 text encoded as Base64. Return `{"reference":[1,2]}` for two submitted parts. Phone waits up to 430 seconds. |
| `sms-read <record>` | Return one stored message. The code `bad_record` means that there is none. |
| `sms-ack <record>` | Remove one stored message. |
| `sim pin status` | Read the card and return its `state`. |

The subscription starts with `events all` and an `ok` line. Keep the connection open and send one JSON object per line: the status, the SIM, the active calls and the stored messages, then `ready`, and after that each change. Report a terminal event once per call. Reconnection does not replay dial requests.

Phone keeps its calls for 20 seconds when the connection is lost. A call that is not reported again before `ready` is over.

```json
{"event":"status","status":{"modem_state":"ready","call_id":null,"ims_call":""}}
{"event":"sim","kind":"snapshot","state":"ready"}
{"event":"ready"}
{"event":"call","id":7,"direction":"incoming","state":"incoming","number":"+12025550100"}
{"event":"call","id":7,"direction":"incoming","state":"active","number":"+12025550100"}
{"event":"call","id":7,"direction":"incoming","state":"ended","number":"+12025550100"}
{"event":"sms","record":"1001.json"}
```

Use `incoming` or `outgoing` for the direction. Supported states include `dialing`, `alerting`, `incoming`, `connecting`, `active`, `held`, `ending` and `ended`. The D211 audio adapter additionally checks the status file for a matching `call_id` and `call` state. It uses an independent subscription and never dials.

From the status Phone reads `modem_state` (`starting`, `ready`, `silent`, `restarting`, `dead` or `off`), and `ims_call` for the call `call_id`. A `bearer` in a call event says the same for that call.

Keep each SMS under a unique numeric name with a `.json` suffix. The agent reads the records that the events name and acknowledges each one only after storage. Here is a single-part record with fictitious data.

```json
{"kind":"sms","time":1735689600,"sms":{"sender":"+12025550100","text":"Hello","time":"2025-01-01T00:00:00Z","alphabet":"gsm7","part":null}}
```

For multipart messages, `part` is an array of the reference, part count and one-based part index. The [store](../src/store.cpp) and [tests](../tests/agent_tests.cpp) cover delivery reports and duplicate imports.

### Older services

A service that answers `events all` with an error gets the requests in their first form: `events`, and commands without `json`. The replies are `ok`, `ok <result>` or `error: <reason>`, and `sms-send` returns `ok reference=1,2`. Phone then

- ends all calls when the connection is lost,
- reads the messages from the directory `spool`, and
- reads the SIM and the bearer of a call from the file `status`.

The `phone-voice` helper carries the sound of 2G and 3G calls there. Newer services do that themselves, and also play the ringing tone of an outgoing call. Phone plays nothing for `alerting`.

## Add a different transport

Implement [Modem](../src/modem/modem.h) in `src/modem/`. Map the typed operations, finish each request once and emit the connection, call, SIM, status and SMS signals. `complete()` tells whether the provider reports everything up to `ready()`. Wire the adapter into `runAgent` in [main.cpp](../src/main.cpp) and the `phone_modem` CMake target. Keep the agent, vCard files, SQLite schema and D-Bus contract unchanged. The optional D211 audio service has its own hardware gate. A different audio provider can implement the [voice control interface](../README.md#call-audio).

The tests use only temporary sockets and invented records. They cover a shared socket, separate command and event sockets, profile rejection, two-way call state and SMS, including the disabled spool case.
