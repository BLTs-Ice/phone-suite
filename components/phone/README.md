# Phone

A Qt 6 dialer and user-session telephony agent for Linux phones. Dial, answer and decline calls, send keypad tones, mute the microphone, use the speaker and view recent calls. Record calls and play them back. Tap a person's name or portrait to see their card. Tap the handset beside a number to call it.

## Install on Omarchy A

Run as your desktop user in a terminal on the ARM64 phone.

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone/main/install.sh | bash
```

Open Phone from the launcher or run `phone`. Setup starts the Phone agent for this desktop user. On devices with a baseband sound path it also enables the call audio helper. Calls and SMS need a configured modem provider. This installer places no calls, sends no messages and leaves mobile data settings alone.

If [Phone Suite](https://github.com/BLTs-Ice/phone-suite) is installed, the script leaves the bundle in place. Update the suite to update this component.

The [installer](install.sh) verifies the SHA-256 digest and package identity before asking pacman to install the [ARM64 release](https://github.com/BLTs-Ice/phone/releases/tag/v0.1.0). The [build recipe](packaging/PKGBUILD) is available separately. To remove this standalone package, run `sudo pacman -R phone`.

## Recommended

[Phone Suite](https://github.com/BLTs-Ice/phone-suite) bundles Phone, Contacts, Messages and the Mobile Data panel. Phone and its agent handle calls and SMS.

Phone can also run on its own. Calls require a separate [modem provider](docs/modems.md) and a compatible audio path. [Cellular](https://github.com/BLTs-Ice/cellular) is an experimental provider for Intel XMM7480 devices.

## Preview

<img src="docs/recents.png" alt="Recent calls with a missed call" width="230"> <img src="docs/contacts.png" alt="Contacts and their phone numbers" width="230"> <img src="docs/keypad.png" alt="Phone keypad" width="230">

<img src="docs/incoming.png" alt="Incoming call from Alice Bennett" width="230"> <img src="docs/call-controls.png" alt="Active call with mute, keypad and speaker buttons" width="230">

The screenshots use a private demo session with the [demo address book](https://github.com/BLTs-Ice/contacts/blob/main/tools/demo.vcf). The call controls use an in-memory audio service.

### Call notifications

<img src="docs/incoming-banner.png" alt="Incoming call notification for Alice Bennett" width="380"> <img src="docs/missed-banner.png" alt="Missed call notification for Ben Carter" width="380">

The incoming banner appears when the call window cannot be shown. An unanswered incoming call produces a missed call notification. Both examples use the Omarchy A banner component with simulated events.

## Hardware and network support

The development phone is an iPhone 8 Plus (D211) running Omarchy A with an Intel XMM7480. On that setup the modem service provides mobile data, incoming and outgoing SMS, circuit-switched voice, VoLTE and Wi-Fi Calling. Carrier support, a registered SIM and a compatible audio path are required. This repository contains the client and voice helper. It does not install a kernel, modem service, firmware or carrier credentials.

With both IMS services enabled, the tested service can transfer an active Wi-Fi call to LTE. In the 3G-only test, loss of Wi-Fi ended the call. The dialer never automatically calls the number again. **Emergency calling is unsupported.** Use a separate working phone for emergency calls.

[Configure a provider or add a transport](docs/modems.md) describes both socket layouts and the D-Bus boundary. A different model can supply its own endpoints and audio provider. The iPhone 6 is an example porting target with no hardware validation here.

## Services

- `phone agent` owns `org.omarchy.Phone`, stores history in `~/.local/share/phone/phone.sqlite`, handles ringtones, notifications and SMS acknowledgements, and presents incoming calls.
- `org.omarchy.PhoneApp.Show` presents the window. `Dial(number)` fills the keypad. `Call(number)` explicitly places a call. `ShowRecordings(numbers)` shows the recorded calls with these numbers. Opening a `tel:` link only fills the keypad.
- The agent and window guard the interval between dial and the first call event. One call is supported at a time. The keypad draft survives a search.

### SIM and network changes

On a compatible provider the agent shows one notification per reported tray removal and confirms insertion once a card is detected. It ignores repeated hardware notices and starts quietly when a card is already present. A PIN or PUK banner opens **Settings → SIM security**. Dialing and SMS submission wait for the SIM to be ready. The call screen follows the active call's VoLTE or Wi-Fi Calling bearer across a handover.

The optional `RadioState()` and `RadioChanged` session bus messages carry only the SIM state, active IMS call ID and access technology. The agent never requests PINs. Service support is required for detection, including a swap between two ready cards.

### Settings

**Settings → SIM security** enters the PIN or PUK of a locked card, turns the PIN on or off and changes it. The provider has to report the lock state, the attempts left and a single-use token. The digits go to its private socket only: not to a command line, D-Bus, the agent or a log. A timeout or a lost answer never causes a second attempt. **Never guess a PUK.** `phone --sim` opens the page.

**Settings → Ringtone** has eleven tones that the app computes itself, and takes your own MP3, OGG, OPUS, FLAC or WAV files up to 40 MB. The app lists the sound files in your home directory, Downloads, Music, Documents and on a plugged-in disk. A tap chooses a tone and plays it once. Your files are copied to `~/.local/share/phone/ringtones`, and the choice is in `~/.config/phone/settings.json`. If a file cannot be played when a call comes in, the Classic tone rings.

**Settings → Language** follows Omarchy unless you choose one of the eight languages for Phone, Messages and Contacts. It changes at once, in the notifications, too.

**Settings → Update** is there when Phone came with [Phone Suite](https://github.com/BLTs-Ice/phone-suite). Opening the page asks GitHub for the newest version, at most once an hour. **Update** downloads and installs it after you enter your password. The installation goes on if you close the app. **Check for updates automatically** is off by default. If it is on, the agent asks GitHub once a day and shows one notification per version.

## Call audio

The cellular service carries the sound of calls itself since the version that has `/usr/lib/cellular/out/voice/cellular-voice`. The user unit of the `phone-voice` helper does not start then, and a running helper ends when it reconnects to such a service. Only an older service needs it for calls over 2G and 3G. The optional helper uses the D211 duplex PCM, ALSA and the PipeWire Pulse server. It checks both the current event and the active call ID before connecting the microphone. It releases audio and the sleep inhibitor when a call is held, disconnected or ended. The IMS service supplies a separate media worker.

Each call starts on the earpiece. **Mute** disconnects microphone capture for that call. **Speaker** switches the route without changing the mute state. WebRTC echo cancellation and residual echo suppression run only on the speaker path. The hardware test covered 16 kHz in both directions. The 8 and 24 kHz paths have synthetic tests.

When the active microphone reports `omarchy.microphone.gain-applied=true`, the call recorder and the optional voice helper use the system level without adding gain. They still limit loud peaks. Other inputs keep adaptive gain. On systems where the cellular service sends your voice, that service needs its own support for the same property.

The active worker owns `org.omarchy.PhoneVoice.Active`. The window reads `State` on interface `org.omarchy.PhoneVoice` at `/org/omarchy/PhoneVoice`. Only the active Phone window may request `SetMuted` or `SetSpeaker` for the current call ID. An external provider can supply its own voice implementation.

### At the ear

During a call on the earpiece Phone reads the proximity sensor ten times a second. While something is near, a black cover fills the window and takes every touch, so a cheek cannot hang up or press a key. The cover goes when the phone moves away. A ringing call stays uncovered and nothing is covered on the speaker. If the sensor stays silent for a second, the cover goes too.

- **Sensor.** The kernel has to offer it under `/sys/bus/iio/devices` with `in_proximity_raw` and a level above zero in `in_proximity_nearlevel`. Phone changes nothing on devices without one. The iPhone 8 Plus needs a kernel driver for its sensor that no Orchard release has yet.
- **Dark panel.** To turn the panel and its touch off as well, Phone asks Omarchy A's power service with `omarchy-powerctl near`, repeated every second, and `far`. No released Omarchy A knows these requests yet. The black cover does the work alone there, with the panel still lit.

### Recording

**In many places, recording a call without the consent of the other side is a crime.** Phone says so once, before the first recording. It plays no announcement to the other side.

**Record** on the call screen starts and stops a recording. Before the other side answers it arms one, which then starts with the call. **Settings → Call recording** records calls without being asked: all of them, only those with people you choose, or all except those. A person counts with every number on their card. Numbers that are not in the contacts are an entry of their own in both lists. The default is off.

A recorded call has a play button in Recents. **Recordings** at the top lists them all, and a contact's card lists those with that person. The player skips by ten seconds, plays at 1.5 and 2 times the speed at the same pitch, copies a recording to Downloads and deletes it. It stops when a call comes in.

- **What is in it.** `phone-recording` takes the other side from the call's own playback stream, so no other app is heard. It takes your side only while the call has the microphone open, so nothing is recorded while you are muted. A held call pauses the recording.
- **Where it is.** Each recording is an Opus file in `~/.local/share/phone/recordings`, roughly 10 to 20 MB an hour, readable only by you. It is named by its time, not by the number. The call log knows whose call it was. Recordings stay until you delete them.
- **Left and right.** The other side is on the left channel and you are on the right, as in a call center. In headphones each has an ear. The phone's own speaker plays both together.
- **While it runs.** The agent keeps the phone awake until the file is complete. The recording ends with a notification when less than 500 MB is free. If the recorder is killed, what it had written until then stays.
- **What it needs.** libpulse and libsndfile, and a call whose sound goes through PipeWire or PulseAudio in streams called `Phone call` and `Phone microphone`. A build without them has no recording.

On the session bus the agent offers `SetRecording(id, on)`, `RecordingState()`, `RecordingCount(numbers)` and `DeleteRecording(id)`, with the signals `RecordingChanged` and `RecordingsChanged`. `tests/check-recording` records and plays synthetic calls in a sound server of its own.

### Local transcripts

In a build with `phone-transcribe`, open **Settings → Transcripts**. Tap a multilingual Whisper model to download it from [the whisper.cpp model repository](https://huggingface.co/ggerganov/whisper.cpp). The app checks the size and SHA-256 before saving it. It selects the downloaded model. You can keep several models, switch between them or delete one. No model is selected or downloaded by default.

| Model | Download | Use |
| --- | ---: | --- |
| Base Q5_1 | 60 MB | Fastest and smallest |
| Small Q5_1 | 190 MB | More accurate on some speech, with a longer wait |
| Medium Q5_0 | 539 MB | Needs the most memory and time. Availability on a device depends on free RAM. |

Open a recording and choose **Transcript → Transcribe**. Leave both languages on Automatic or set either speaker's language to help with short replies. Automatic detection runs on each stretch of speech and supports languages beyond the eight manual choices. Phone transcribes in the original language. Tap a line to hear that part of the call. Check the audio before relying on words or numbers.

The worker uses two CPU threads. It reads Phone’s 16 kHz stereo files and runs Silero voice activity detection on each channel separately. The channel identifies the side of the call, so two people on the same end share a label. Overlapping speech on different ends keeps both times. Echo or a speakerphone can still put a voice on both channels. There is no dependency on Apple frameworks or Neural Engine support.

For local transcription, audio and text stay on the device. Model files live in `~/.local/share/phone/models/`. A completed transcript is an owner-only `.opus.transcript.json` file alongside its recording. **Copy to Downloads** copies only the audio. Deleting a recording also removes its transcript. You can delete the transcript alone and transcribe again with another model. Removing a model keeps completed transcripts. One recording can be processed at a time while Phone is open. A call or quitting Phone cancels unfinished work.

### Optional Omarchy agent

Choose and sign in to an agent in Omarchy. From **Transcript → Default agent**, review the sharing prompt and tap **Send** for this recording. Local transcription never invokes an agent automatically. Phone uses the selected account without asking for credentials. The agent and its provider may transmit or retain data according to their settings and policies. Check consent before sharing a call.

| Omarchy default | What is sent |
| --- | --- |
| Claude, Codex, Grok | Whisper text with channel, language and timing, plus the saved contact name. If there is no transcript, select a local model first. Its draft stays in memory. These clients review text and cannot verify it against audio. |
| OpenCode 2.4.6+ with Google Gemini Flash | Both channels as separate mono files, duration and contact name. Maximum 15 minutes. Requires the native Google connection. Phone selects the google/gemini-flash-latest route to avoid a fallback to an unrelated provider. The bridge checks for two completed audio reads and requests removal of its own temporary OpenCode session when the command exits. An interrupted session may remain in the client. No local model is required. |

The left channel uses the saved contact name or **Other person**. The right channel is **You**. Phone asks the agent to detect changes in language and keep the original speech. Text review preserves the original timestamps and speakers. The result is temporary. Close the reply to restore any saved local transcript. Leaving this view or receiving a call cancels a pending request. Cancellation cannot recall data already sent. An unsupported agent, login error or malformed response never switches providers.

The agent bridge needs Python 3, FFmpeg, the Omarchy CLI and an installed client. No client or model is bundled. The automated tests use synthetic stereo and simulated client replies. Provider versions, permissions and accounts affect live results.

## Build and install

Use a C++17 compiler, CMake 3.21 or newer, Qt 6 with Quick Controls, QML, Network, D-Bus, SVG, image formats, SQLite and Qt Test. The [test workflow](.github/workflows/test.yml) lists the Arch Linux packages.

To build the optional CPU transcription helper, include libsndfile with Opus support and pass `-DPHONE_BUILD_TRANSCRIPTION=ON` to CMake or `bin/build`. The suite enables it. CMake fetches the [pinned whisper.cpp source](transcription/whisper.json) including Silero VAD v6.2.0. Set `PHONE_WHISPER_ARCHIVE` to the absolute path of that source tarball to build offline. The same digest is checked in either case. Speech recognition weights are separate and never bundled with the app.

The regular tests need no models. For an offline inference test, install FFmpeg and eSpeak NG, then run the following with an already downloaded Base model.

```sh
tests/check-transcription build/phone-transcribe ~/.local/share/phone/models/ggml-base-q5_1.bin
```

The tests use a private session bus provided by `dbus-run-session`. Run `bash tests/check-install` after building to check both the system and relocated launchers in a temporary directory.

For the D211 voice helper, add the development files for ALSA, libpulse, libsystemd and webrtc-audio-processing-1. Recording also needs libsndfile. On another device pass `-DPHONE_BUILD_VOICE=OFF` to leave out the PCM helper. The UI and command/event adapter build without these audio libraries.

```sh
bin/build -DCMAKE_INSTALL_PREFIX="$HOME/.local"
CMAKE_BUILD_PARALLEL_LEVEL=2 bin/test
cmake --install build
```

After configuring the provider, run `systemctl --user daemon-reload` and `systemctl --user enable --now phone-agent.service`. On a compatible D211 with an older service and a matching audio configuration enable `phone-voice.service` too. Both are optional for a UI demo.

For software-rendered labwc sessions, configure with `-DPHONE_DBUS_SOFTWARE=ON` so a D-Bus activation uses the same Qt Quick backend as the home screen.

## Try sample data

Use a temporary home and an isolated session bus for demos. The examples use the +1 country code. No SIM or running modem is required.

```sh
(
  dir="$(mktemp -d)"
  export HOME="$dir" XDG_DATA_HOME="$dir/data" XDG_CONFIG_HOME="$dir/config" XDG_STATE_HOME="$dir/state"
  export PHONE_COUNTRY_CODE=1 CONTACTS_DIR="$dir/people"
  mkdir -p "$CONTACTS_DIR"
  # Optionally import the sample names from a sibling Contacts checkout.
  if [ -x ../contacts/build/contacts ]; then ../contacts/build/contacts import ../contacts/tools/demo.vcf; fi
  tools/demo-store "$dir/demo.sqlite"
  PHONE_STORE="$dir/demo.sqlite" dbus-run-session --config-file=tools/demo-bus.conf -- ./build/phone
)
```

## Language and appearance

Phone includes eight languages. Choose [English](src/i18n/en.json), [French](src/i18n/fr.json), [German](src/i18n/de.json), [Italian](src/i18n/it.json), [Portuguese](src/i18n/pt.json), [Russian](src/i18n/ru.json), [Spanish (Mexico)](src/i18n/es-MX.json) or [Turkish](src/i18n/tr.json) in Omarchy or in **Settings → Language**. Without a choice of its own the app follows `~/.config/omarchy/language`. It falls back to English.

To add a language, place the translated JSON in [src/i18n](src/i18n) and register it in [resources.qrc](src/resources.qrc). The entry `English` holds the name of the language in itself, for the list in the settings. Preserve placeholders and plural categories. Run the catalog tests before submitting a change.

All three apps honor `PHONE_COUNTRY_CODE`. A Turkish system locale or the value `90` enables Turkish national number formatting. In other regions national numbers pass through as dialled. An explicit international prefix is preserved. Use the same setting for the agent and all three apps.

Omarchy A packages can set `-DOMARCHY_ICON_SETS=ON` when configuring CMake with the system prefix. This installs theme templates in the Papercraft and Arcade sets. The Original set uses the standard hicolor SVG. For an existing per-user installation, use the [theme icon helper](https://github.com/BLTs-Ice/phone/blob/main/tools/theme-icons) from Phone.

The [icon template](share/phone.svg.tpl) follows the Omarchy palette. The icon is called `org.omarchy.Phone`, because other icon themes have a device called `phone`. A package can place the template at `$OMARCHY_PATH/icons/papercraft/org.omarchy.Phone.svg.tpl` and in the corresponding Arcade directory. Per-user overrides live in `~/.config/omarchy/icons/<set>/`. Omarchy leaves an existing user SVG in place. Keep a backup of the stock [SVG](share/phone.svg) when converting a local installation. Reinstalling Phone preserves an existing theme link.

## Shortcuts

| Key | Action |
| --- | --- |
| `0`–`9`, `*`, `#`, `+` | Type a number, or send a tone in a call |
| `Backspace` | Delete the last digit |
| `Enter` | Call the number, or answer a ringing call |
| `Ctrl+Enter` | Hang up, or decline |
| `R` | Record the call, or stop |
| `Space`, `Left`, `Right` | Play or pause a recording, skip back or forward |
| `Tab`, `Shift+Tab` | Move forward or back through Recents, Contacts, Keypad and Settings |
| `Esc` | Clear the keypad number or the focused contact search |
| `?`, `F1` | Show or hide the shortcuts |
| `Q`, `Ctrl+Q` | Quit |

## License

[MIT](LICENSE).

## Per-user theme icons

After installing one or more apps into `~/.local`, run `tools/theme-icons install` as the desktop user in Omarchy A. The helper checks each installed stock SVG, saves a backup in the user's local state directory, and registers the templates with the native theme renderer. It refuses to replace personal icons. Theme changes continue to work without a background process.

Use the backup directory printed by the command. Run its `theme-icons check` to verify the current installation or `theme-icons restore` to restore the previous icons. If you have edited the registered icons, save your changes first. The helper stops if an icon differs from the expected version.
