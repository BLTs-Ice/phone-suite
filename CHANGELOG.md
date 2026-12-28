# Changelog

Release dates use UTC. See the [device support table](README.md#device-support) for compatibility and [Phone's update instructions](README.md#update) for installation.

## [0.1.16.2](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.16.2) · Development release · 2026-12-28

- Choose a multilingual Whisper model in Phone settings. Base, Small and Medium are optional downloads with independent file verification.
- Transcribe saved stereo calls locally. Each side has its own language setting. Tap a timestamped line to play the audio or delete the transcript while keeping the recording. The CPU worker stops when a call starts.
- Request an optional, temporary reply from Omarchy’s default agent after confirming what to share. Claude, Codex and Grok review local text. OpenCode with Google Gemini Flash can transcribe separate audio channels. Phone shows the other person’s saved name and labels your side as You.
- Phone checks the microphone each time it opens. When the system already applies gain, the recorder and optional call helper skip the second boost. Peak limiting, speakerphone echo cancellation and mute stay active. Other inputs keep their previous gain.
- Added tests for both kinds of input under the same device name, including the recorded track and the voice sent by the helper. Providers that handle call audio, including `cellular-intel`, need their own update.

## [0.1.15](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.15) — 2026-12-27

- Setup now uses a running modem service on the shared socket before attempting Intel provisioning. A compatible service can supply features on an unlisted device.
- Phone and Messages check outgoing calls and SMS separately. If the provider withdraws SMS support, the agent stops queued messages and leaves an ongoing submission alone.
- Mobile Data can show Wi-Fi Calling and network controls without a data switch. The SIM security button can open Phone on an external provider.
- Added isolated tests for a service that starts after the session, independent clients, call control, two-way SMS and IMS preferences. See [device support](README.md#device-support) for hardware evidence.

## [0.1.14](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.14) — 2026-12-27

- On the Intel iPhone 7 and 7 Plus, setup allowed the cellular service to power up a provisioned XMM7360 modem when its PCI slot was off.
- Mobile Data opened SIM security in Phone on D101 and D111 when the SIM was locked. Both paths were checked in simulation.

## [0.1.13](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.13) — 2026-12-27

- Fixed clipped bold text in Phone, Messages and Contacts on the iPhone 8 Plus.
- Distinguished a failed update check from an installation failure. Renamed the daily notification setting to **Check for updates automatically**.

## [0.1.12](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.12) — 2026-12-27

- Added **Phone → Settings → Update** and the `phone-suite-update` command for updating all four components. Daily update notifications are optional.
- Added a shared language setting for Phone, Contacts, Messages and their notifications.

## [0.1.11.1](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.11.1) — 2026-12-27 (pre-release)

- Previewed the in-app update page and shared language settings.

## [0.1.11](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.11) — 2026-12-27

- Introduced manual and automatic call recording, playback from Recents and recording management.
- Adjusted recording levels for quiet microphones and restored the Mobile Data controls on the updated Omarchy A desktop.

## [0.1.10.4](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.10.4) — 2026-12-27 (pre-release)

- Adjusted microphone levels in the call recording preview after testing on an iPhone 8 Plus.

## [0.1.10.3](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.10.3) — 2026-12-27 (pre-release)

- Introduced the first call recording preview, initially checked with synthetic calls.

## [0.1.10](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.10) — 2026-12-25

- Refreshed app icons after installation and fixed vCard imports on Omarchy A, including when Contacts was already open.
- Added proximity-based touch protection during earpiece calls and display blanking on supported systems.

## [0.1.9](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.9) — 2026-12-24

- Fixed startup with modem files copied by the system installer. Setup began reading PCI addresses and firmware locations from the provider's device profiles.

## [0.1.8](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.8) — 2026-12-24

- Moved SIM PIN and PUK actions into Phone settings. Messages and Mobile Data directed users there when a SIM was locked.
- Added ringtone selection and custom sound imports. Improved modem status and error descriptions.

## [0.1.7](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.7) — 2026-12-16

- Added the Mobile Data tile to Control Center and a signal indicator to the lock screen. Setup checked SIM state, active calls and provider capabilities before changing preferences.

## [0.1.6](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.6) — 2026-12-16

- Published the native ARM64 package with a shared address book, selective SIM contact import, SIM security, live call transport indicators and a standalone Mobile Data panel. Camera shipped separately.

## [0.1.3](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.3) — 2026-12-12

- Updated the Camera preview image. Application and panel behavior stayed the same.

## [0.1.2](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.2) — 2026-12-12

- Added Camera to the original image bundle.

## [0.1.1](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.1) — 2026-12-12

- Expanded the apps and panel to eight languages and followed the Omarchy language setting.

## [0.1.0](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.0) — 2026-12-12

- Packaged Phone, Contacts, Messages and the Mobile Data panel together for the first time.

## Hardware tests

The following results were recorded on an Intel iPhone 8 Plus (D211) with earlier builds. Each result applies to the tested provider, kernel, SIM and carrier.

- [0.1.8](https://github.com/BLTs-Ice/phone-suite/blob/v0.1.8/README.md) — A 2G call, ringtones and settings worked with [Cellular 8873ba6](https://github.com/BLTs-Ice/cellular/tree/8873ba67f05cde1b6c10b25eda4718de273d76e4). The [test record](https://github.com/BLTs-Ice/phone-suite/blob/v0.1.14/README.md) also covers SMS, VoLTE and Wi-Fi calls and the Mobile Data panel with the preceding provider.
- [0.1.9](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.9) — Installation and setup worked with [Cellular d7d9fb9](https://github.com/BLTs-Ice/cellular/tree/d7d9fb9d5aa711d466e959a2e85e498e5708c83d).
- [Call recording preview](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.10.4) — Two 2G calls were recorded on the phone.

For modem-level results such as LTE data and handover between VoLTE and Wi-Fi Calling, see the [provider validation record](https://github.com/BLTs-Ice/cellular/blob/b0c0dad23700acfa036ae239d88c9ff8c563212e/docs/validation.md).
