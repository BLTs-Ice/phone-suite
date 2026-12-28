# Phone Suite

Phone, Messages, Contacts and the Mobile Data panel in one package for **ARM64 Omarchy A**.

[Features](#supported-features) · [Device support](#device-support) · [Install](#install-or-update-on-a-phone) · [Update from Phone](#update) · [Preview](#preview) · [Changelog](CHANGELOG.md)

**[Development release 0.1.16.2](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.16.2)** · Install this preview with the commands below. The stable updater continues to follow the latest stable release. Download speech models separately in Phone settings.

## Supported features

### [Phone](components/phone)

| Feature | What you can do |
| --- | --- |
| Voice calls | Dial a number or a contact, answer or decline incoming calls, end a call and see recent and missed calls. Phone supports one call at a time. |
| VoLTE and Wi-Fi Calling | Make and receive calls over LTE or Wi-Fi. The call screen shows the active connection when the provider reports it. Switching between the two during a call depends on the provider and carrier. |
| In-call controls | Mute the microphone, switch between the earpiece and speaker, and send keypad tones (DTMF). The speaker path supports echo cancellation with compatible audio hardware. |
| [Call recording](components/phone/README.md#recording) | Tap **Record** during a call or use **Settings → Call recording** for all calls, selected contacts or exceptions. Automatic recording is off by default. |
| Playback | Open **Recents → Recordings** or a contact’s card. Skip ten seconds, play at 1.5× or 2×, save a copy to Downloads or delete a recording. |
| [Local transcripts](components/phone/README.md#local-transcripts) | Download Base (60 MB), Small (190 MB) or Medium (539 MB) in **Settings → Transcripts**. Open **Recents → Recordings**, choose a recording, then **Transcript → Transcribe**. Tap a line to listen. |
| Ringtones and alerts | Choose a built-in ringtone or import an audio file. Receive incoming and missed call notifications. |
| SIM security | Unlock with a PIN or PUK, change the PIN and turn PIN protection on or off when the provider supports it. Never guess a PUK. |
| [Proximity sensor](components/phone/README.md#at-the-ear) | Block accidental touches at your ear. Turning the display off also requires desktop power support. |
| Settings | Choose the language for Phone, Contacts and Messages, and [update the whole suite](#update) from Phone. |

Recording needs compatible PipeWire or PulseAudio call streams. Files are stored locally in Opus format. **Get consent before recording.** Phone does not announce recording to the other person.

Local transcription uses the CPU. Automatic language detection runs per utterance. Choose a language for each speaker to improve recognition of short replies. Local transcription works offline once the model is on the phone. Deleting a recording removes its local transcript. Removing a model keeps existing transcripts. Performance on the iPhone 8 Plus still needs verification.

**[Optional agent](components/phone/README.md#optional-omarchy-agent)** · Choose and sign in to an agent in Omarchy. The Transcript page asks before sending data. Claude, Codex and Grok review the Whisper text, labels and timing. OpenCode with Google Gemini Flash can receive separate audio channels for calls up to 15 minutes. The left channel uses the saved contact name or Other person. The right channel is You. Check consent before sharing. The provider may retain data. Phone shows the response only in this view. We tested this integration with simulated clients.

If the active microphone reports `omarchy.microphone.gain-applied=true`, Phone uses the system level for your side of a recording and for calls handled by its optional voice helper. Other microphones keep adaptive gain. When the cellular service carries your voice, it controls the level the other person hears. Update that service separately for the same behavior.

### Messages, Contacts and Mobile Data

| Component | Features |
| --- | --- |
| [Messages](components/messages) | Send and receive SMS, search conversations by contact, retry failed messages and see delivery reports when available. The composer estimates the number of SMS parts for GSM and Unicode text. |
| [Contacts](components/contacts) | Search by name, company or number. Edit contact cards, add photos, import vCards and preview selected SIM contacts. Open calls, messages and recordings from a contact’s card. |
| [Mobile Data](components/mobile-data) | View signal and connection status, toggle data, choose a 2G, 3G or 4G limit and set VoLTE and Wi-Fi Calling independently. Open SIM security in Phone when a SIM is locked. |

SIM contact import requires provider support. It skips duplicates and discards an open preview if the SIM changes. Mobile Data shows only the controls reported by the service and allowed by the device profile.

## Device support

Local contacts, saved messages and call history work offline. Calls, SMS, mobile data, VoLTE and Wi-Fi Calling depend on the [modem service](#connect-the-modem), call audio support, SIM and carrier. A new phone can use the same package as soon as its service implements that interface.

**The Intel iPhone 8 Plus is the only model where we have tested Phone Suite on physical hardware.** The table separates those earlier app tests from reports about the modem service alone. We tested the current package in isolated ARM64 sessions.

### Tested on hardware

| Device | What was verified | Scope |
| --- | --- | --- |
| iPhone 8 Plus, Intel (D211) | Installation and setup, ringtones, 2G calls, SMS, VoLTE, Wi-Fi Calling and the Mobile Data panel. Separate modem tests confirmed LTE data. | [Earlier app tests](CHANGELOG.md#hardware-tests) and [provider tests](https://github.com/BLTs-Ice/cellular/blob/b0c0dad23700acfa036ae239d88c9ff8c563212e/README.md#what-has-been-tested) |
| iPhone 7, Intel (D101) | A contributor verified modem startup, SIM detection and mobile data, including disconnecting and reconnecting. Phone Suite was tested in simulation. | [Provider only](https://github.com/BLTs-Ice/cellular/pull/4) |
| iPhone XR (N841) | Testers confirmed LTE data, two-way SMS and data after sleep. The current provider has no call support on this model. The [reported VoLTE calls](https://github.com/BLTs-Ice/cellular/issues/6#issuecomment-8140664787) used a modified provider. | Provider only. [Telstra](https://github.com/OrchardLinux/packages/pull/97#issuecomment-8107881115) and [AT&T network](https://github.com/BLTs-Ice/cellular/issues/6) reports. |

### Expected support and limits

| Device | What to expect |
| --- | --- |
| iPhone 7 Plus, Intel (D111) | Same XMM7360 provider family as D101. Setup and app integration passed in simulation. Physical testing is still needed. |
| iPhone 8, Intel (D201) | The XMM7480 profile includes data, voice and IMS. The app passed a simulated provider test. Physical testing is still needed. |
| iPhone X, Intel (D221) | An XMM7480 profile exists. Data and SMS need hardware tests. Calls require kernel audio support that the current port lacks. |
| iPhone 6 (N61), Qualcomm iPhone 7 (D10) and other ARM64 devices | Bring a compatible provider for the modem. We exercised N61 and D10 identifiers with simulated services. The Intel profiles apply only to Intel modems. |

We also tested a model absent from the device list. On both that model and N61, a running Phone agent discovered a simulated service without any Intel software. The [offline tests](#test-an-edge-image-offline) check requests and responses. Real network traffic, call audio and carrier registration require a separate hardware test.

**Emergency calling is unsupported.** Keep a working phone available for emergencies. See [Phone's network limitations](components/phone/README.md#hardware-and-network-support).

## Update

### From the Phone app

1. Open **Phone → Settings → Update**. This page shows the installed version and any available release.
2. Tap **Check for updates** if needed. Read the changes, then tap **Update**.
3. Enter your password in the system prompt. When installation finishes, tap **Restart app**. Reopen Contacts and Messages if they were running.

One update installs **Phone, Messages, Contacts and Mobile Data together**. It preserves contacts, conversations, call history, ringtones, app settings and modem preferences. Finish any active call before updating.

Turn on **Check for updates automatically** for a daily check and notification. You still decide when to install.

### From a terminal

Run `phone-suite-update` as your desktop user. If your installation has no Update page or updater command, use the [installer](#install-or-update-on-a-phone) with `--apps-only` to preserve modem preferences.

The app and terminal updater follow the [latest stable release](https://github.com/BLTs-Ice/phone-suite/releases/latest). We stage test builds on [phone-suite-dev](https://github.com/BLTs-Ice/phone-suite/tree/phone-suite-dev). To try a build before it becomes stable, look for a **Pre-release** on the [releases page](https://github.com/BLTs-Ice/phone-suite/releases) and follow its installation instructions.

## Install or update on a phone

Open a terminal in an **ARM64 Omarchy A** session and run the installer as your desktop user. It installs all four components in one pacman transaction.

**On a provisioned phone, default setup enables mobile data, VoLTE and Wi-Fi Calling where supported. Your carrier may charge for data, including roaming.** Setup places no calls and sends no SMS.

```sh
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone-suite/phone-suite-dev/install.sh | bash
```

To install the apps and preserve your modem settings, use this command instead.

```sh
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone-suite/phone-suite-dev/install.sh | bash -s -- --apps-only
```

The [installer](install.sh) checks the SHA-256 digest, package name and version before asking pacman to install the package. Enter your password only at the local sudo prompt. Setup enables the Phone agent for your user account. On D211 with baseband audio it also enables the legacy call audio helper when needed.

- **Standalone packages** — pacman asks before replacing `phone`, `messages`, `contacts` and `mobile-data`. Answer `y` to continue.
- **Local builds** — the installer moves older programs that would take precedence into `~/.local/state/phone-suite/replaced-<date>`.
- **Personal data** — the installer leaves `~/.local/share/contacts`, `~/.local/share/phone` and `~/.config/phone` in place.

### Manual installation

Download the package and checksum list from the [ARM64 release](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.16.2). In the download directory, verify the file before installing.

```sh
grep -F '  phone-suite-0.1.16.2-1-aarch64.pkg.tar.zst' SHA256SUMS-0.1.16.2 | sha256sum -c - &&
  sudo pacman -U ./phone-suite-0.1.16.2-1-aarch64.pkg.tar.zst &&
  phone-suite-setup --apps-only
```

Use `phone-suite-setup --apps-only` to restore a missing bar widget without changing modem settings. Existing placements are preserved. Use `phone-suite-setup --cellular` to request supported data and calling preferences and report an error if provisioning or the SIM is unavailable.

### Remove Phone Suite

Run `sudo pacman -R phone-suite`. Sign out and back in if the desktop still shows the old controls. Personal data, the separate modem service and its preferences stay in place. Turn off mobile data first if you no longer want it.

## Desktop controls

Tap **Mobile Data** in Control Center to switch data on or off. Press and hold the tile to open the network and calling settings. Signal strength appears beside Wi-Fi in the top bar and on the lock screen. On a desktop with a mouse, click the signal bars to open the panel.

Control Center and the lock screen integrations are tested against [Omarchy A Edge](https://github.com/OrchardLinux/omarchy-a/tree/e049fe707ea094c06ba449800e765c1635250480). If an update changes those desktop files, the original controls take over and the top bar popup remains available with a mouse. Setup keeps your layout and waits for the desktop to unlock before refreshing it.

## Preview

| [Phone](components/phone) | [Contacts](components/contacts) | [Messages](components/messages) |
|:---:|:---:|:---:|
| <img src="components/phone/docs/call-controls.png" width="200" alt="Call controls"> | <img src="components/contacts/docs/card.png" width="200" alt="Contact details"> | <img src="components/messages/docs/screenshot.png" width="200" alt="SMS conversation"> |

### [Mobile Data](components/mobile-data)

<img src="components/mobile-data/docs/mobile-4g.png" width="324" alt="Mobile Data with VoLTE and Wi-Fi Calling"> <img src="components/mobile-data/docs/mobile-3g.png" width="324" alt="Data controls for a modem reporting only 2G and 3G">

The top bar and Control Center adapt to the device profile and the provider's reported capabilities. The two examples use simulated radio support. They do not imply support for an untested iPhone.

### Notifications

<img src="components/messages/docs/sms-banner.png" width="332" alt="Incoming text message"> <img src="components/phone/docs/missed-banner.png" width="332" alt="Missed call">

All previews use demo data.

## Languages

All four components follow Omarchy’s language setting and fall back to English. They include English, French, German, Italian, Portuguese, Russian, Spanish (Mexico) and Turkish. Browse the catalogs for [Phone](components/phone/src/i18n), [Contacts](components/contacts/src/i18n), [Messages](components/messages/src/i18n) and [Mobile Data](components/mobile-data/cellular/i18n).

## Connect the modem

If your provider already exposes the shared interface, setup uses it without starting a second service. The provider handles its own firmware, SIM, carrier access and call audio. A running Phone agent also detects a service that starts after login.

### Intel phones

Install a compatible kernel and [cellular-intel](https://github.com/BLTs-Ice/cellular). Use the [modem files](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#modem-files) and [activation ticket](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#activation-ticket) from that phone. Store the ticket once with `sudo cellular provision FILE`. Setup checks the device profile and provisioning files before it starts the Intel service. It never enters a PIN or PUK.

- Intel iPhone 7 and 7 Plus require a provider with [XMM7360 profiles](https://github.com/BLTs-Ice/cellular/tree/b0c0dad23700acfa036ae239d88c9ff8c563212e/devices) and ICE16 files.
- Intel iPhone 8, 8 Plus and X use XMM7480 profiles and ICE17 files. See [device support](#device-support) for audio limits.
- For a locked SIM, open **Phone → Settings → SIM security**. After unlocking, rerun `phone-suite-setup --cellular` if you want setup to enable the supported preferences. A saved VoLTE or Wi-Fi Calling preference does not guarantee registration with your carrier.

If you are moving from a board-specific service, review the [profile migration notes](components/phone/docs/modems.md#intel-package-upgrades). Image builders using this provider should include `cellular-intel aarch64` in the image package list.

### Other providers

A new board needs no entry in Phone Suite if its provider implements this interface.

| Interface | Used for |
| --- | --- |
| [`/run/cellular/control.sock`](components/phone/docs/modems.md#command-and-event-protocol) | Phone subscribes with `events all` and handles calls and SMS for the desktop. |
| [`/run/cellular/status.json`](components/mobile-data/README.md#provider-contract) | The panel reads hardware state, connection, preferences and capabilities. |
| `/usr/bin/cellular` | Setup reads `status`. The panel and setup request data, network limits and IMS preferences. |

Report `calls`, `sms`, `data`, `networks`, `volte` and `wifi_calling` in the `capabilities` object. Older services that omit `calls` and `sms` keep both features. An SMS-only service should explicitly disable the other features. SIM PIN controls and SIM contacts are separate capabilities.

A kernel driver, a QMI device or a custom command-line tool alone needs an adapter to this interface. See the [modem setup guide](components/phone/docs/modems.md) and the [simulated provider](tests/edge/provider.py).

## Build from source

Download the [source ZIP](https://github.com/BLTs-Ice/phone-suite/archive/refs/heads/phone-suite-dev.zip) or clone the repository. Both include the four components without submodules.

Use a native Linux system with Python 3.11+, FFmpeg (including ffprobe), Git, CMake, a C++17 compiler, Make, pkg-config, D-Bus, Qt 6 Base, Declarative, SVG, Image Formats and an SQLite Qt driver. The optional D211 call audio helper uses ALSA, libpulse, libsystemd and webrtc-audio-processing-1. Recording and local transcription use libsndfile with Opus support. The CPU helper builds from the [pinned whisper.cpp archive](components/phone/transcription/whisper.json). To reuse a verified download, export `PHONE_WHISPER_ARCHIVE` with the absolute path to the source tarball before running `./suite`. No Whisper speech recognition weights are included in the package. The panel tests use the Qt tools under `/usr/lib/qt6/bin` on Arch Linux.

```sh
./suite verify
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach e049fe707ea094c06ba449800e765c1635250480
```

Build the native package on an aarch64 Arch Linux host with `base-devel`. Run makepkg as an ordinary user.

```sh
./suite device ../omarchy-a -j 2
(cd out/device-0.1.16.2 && makepkg)
python3 tests/check_device.py out/device-0.1.16.2/phone-suite-0.1.16.2-1-aarch64.pkg.tar.zst
```

For an offline test of the recognizer with speech generated by eSpeak NG and FFmpeg, run `components/phone/tests/check-transcription out/phone/phone-transcribe /path/to/ggml-base-q5_1.bin`. See [local transcripts](components/phone/README.md#local-transcripts) for model locations and limitations.

To check the call helper and recorder, run `components/phone/tests/check-recording out/phone/recording_tests` after the native build. It uses private PipeWire sessions with synthetic audio and checks both microphone policies under the same source name. It needs PipeWire, pipewire-pulse, WirePlumber, pactl, pacat and permission to create an unprivileged user namespace.

### Optional image overlays for builders

```sh
./suite package ../omarchy-a -j 2
./suite panel ../omarchy-a
python3 tests/check_package.py out/phone-suite-0.1.16.2-$(uname -m).tar.gz out/mobile-data-0.1.16.2-any.tar.gz
```

The `package` command verifies [the four source snapshots](components.lock), runs tests and builds a combined staging archive under `out/`. The optional `panel` command runs the panel tests and builds just Mobile Data. Both use temporary copies of the pinned desktop sources. They leave the checkout and the running desktop intact.

Each archive is an **image staging overlay for the pinned Omarchy A revision**. Extract it into an empty directory and merge the contents of `phone-suite/` or `mobile-data/` into the image staging tree. Choose one overlay. Copying it over a running desktop can break package ownership. Rebuild when updating Omarchy A. Only the combined archive includes architecture-specific executables.

## Use one component

| Component | Can run on its own | Additional requirements |
| --- | --- | --- |
| [Phone](components/phone) | Dialer and local history | The user agent and a modem service handle calls. The optional D211 voice helper also needs duplex PCM. |
| [Contacts](components/contacts) | Local address book and vCard import | The call and text actions open Phone and Messages when installed. |
| [Messages](components/messages) | Conversation viewer | Sending and receiving SMS requires the Phone agent and a configured provider. |
| [Mobile Data](components/mobile-data) | Standalone shell plugin | The bar, lock screen and Control Center read the modem's status. Controls appear when the provider reports hardware. |

The three applications each include a `bin/build` and a `bin/test`. You can run them from the corresponding component directory. After building, run `bash tests/check-install` for a temporary installation check. Mobile Data integrates with Omarchy A using `python3 shell-patch.py --check PATH_TO_OMARCHY_A` and `python3 shell-patch.py PATH_TO_OMARCHY_A` from its own directory.

## Build separate Orchard packages

Use a clean [OrchardLinux/packages](https://github.com/OrchardLinux/packages) checkout and a disposable copy of the pinned Omarchy A source. Generate the local Arch recipes outside the suite checkout.

```sh
./suite recipes ../packages/packages
python3 tests/check_recipes.py
./suite prepare ../omarchy-a
```

The recipes include each app's exact sources and checksum. The generator refuses to replace existing recipes. `prepare` edits the disposable desktop checkout to integrate Mobile Data. The desktop package owns the shell files. For a layout with a single Wi-Fi item, the migration adds Mobile Data beside it and preserves an existing position or an explicit opt-out.

Add one line per desired application to `../omarchy-a/system/orchard-packages.txt`. Select all three with the following lines.

```text
contacts aarch64
messages aarch64
phone aarch64
```

Run `orchard build ../omarchy-a --platform apple-16k --packages ../packages`. The distribution checkout determines the channel. For an Edge image, use the Edge desktop package and matching repository inputs. The suite leaves kernel and channel selection to the distribution. Skip the combined overlay when building individual packages.

## Test an Edge image offline

On a native ARM64 Linux host with Bubblewrap, unpack the image's `rootfs.tar.zst` into a fresh directory. Use an image with the three apps and the panel. Pass the directory containing the extracted `usr/` and `etc/` to the test. The default test uses the packaged Intel client and checks SIM contact pagination. The `--external` test hides the Intel service and profiles and substitutes an independent client without SIM contact support.

```sh
tests/check-edge ../unpacked-root
tests/check-edge ../unpacked-root n61 --external
tests/check-edge ../unpacked-root unlisted --external
# For the native package, also test shell registration and the provisioning guard.
tests/check-setup ../unpacked-root
# Installer tests require a matching installer version and SHA-256 in a disposable test checkout.
tests/check-installer ../unpacked-root out/device-0.1.16.2/phone-suite-0.1.16.2-1-aarch64.pkg.tar.zst
# Use an image without Phone Suite for the tests that install packages.
tests/check-upgrade ../clean-root out/device-0.1.16.2/phone-suite-0.1.16.2-1-aarch64.pkg.tar.zst ../phone-suite-0.1.15-1-aarch64.pkg.tar.zst
tests/check-update ../clean-root out/device-0.1.16.2/phone-suite-0.1.16.2-1-aarch64.pkg.tar.zst ../phone-suite-0.1.15-1-aarch64.pkg.tar.zst
```

`check-update` updates from one package to the other the way Phone's settings do.

The test starts the image's programs with a blank home directory, a private session bus and a headless Wayland display. It opens all three applications, checks that the user agent changes the Phone and Messages screens and verifies that the three D-Bus launchers reuse their windows. It exercises the Mobile Data popup, Control Center, lock screen indicator, paginated SIM contact reads, a simulated SIM swap and a masked unlock. A local test socket checks command order and rejects duplicate requests. The setup test uses the image's plugin registry with an in-memory bar layout and substitutes for sudo and systemctl. It checks two provider formats, locked cards, active calls and repeated setup. The installer test simulates downloads and privileged commands. It rejects truncated or corrupt archives and older versions.

The optional second argument sets the simulated board. In external mode the agent starts first and rejects calls and messages while offline. The same process then discovers the provider. The test dials and ends a synthetic call, stores an outgoing and an incoming SMS, and switches data, network limits, VoLTE and Wi-Fi Calling against a private socket. It has no access to host devices or network interfaces. A hardware test is still needed for SIM registration, network traffic, calls, SMS and audio.

## Licenses

Each snapshot retains its own license. Phone, Contacts and Messages use MIT. The suite tooling and the Mobile Data integration use GPL-2.0-or-later. The shell files come from [Omarchy A](https://github.com/OrchardLinux/omarchy-a/tree/e049fe707ea094c06ba449800e765c1635250480) with the [shell license](LICENSE.shell) included. Omarchy A itself is distributed under GPL-2.0-or-later.
