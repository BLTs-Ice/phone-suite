# Changelog

Release dates use UTC. See the [device support table](README.md#device-support) for compatibility and [Phone's update instructions](README.md#update) for installation.

## [0.2.5](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.5) — 2027-01-01

- Mobile Data now distinguishes 4G connectivity from VoLTE registration.
- If the last VoLTE attempt reported a connection ID conflict (CID), the panel shows it. This update does not change modem settings. It does not fix the underlying IMS registration failure.

## [0.2.4](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.4) — 2027-01-01

- Mobile Data and the lock screen signal bars work with the updated Omarchy A Edge Control Center. On supported iPhones the torch shares the two rows of shortcuts.
- Both earlier desktop layouts remain supported. The suite checks the whole set of shell files before enabling its controls and leaves the desktop's own files intact.

## [0.2.3](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.3) — 2026-12-31

- Phone leaves national numbers to the modem service by default. If a service requests international format and supplies the SIM’s home country, Phone can add the country code. The desktop language and the former `PHONE_COUNTRY_CODE` setting no longer affect outgoing calls.
- Switching SIMs or reconnecting clears the previous dialling plan. International prefixes, short numbers and service codes keep their original digits. A contact search can still match local and international forms.
- Open **Mobile Data → Signal** to see the current network name when the modem reports it. On iPhone, “WiFi” beside the name indicates Wi-Fi Calling. During a call the label follows the reported connection. The top bar and lock screen keep their existing indicators.

## [0.2.2](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.2) — 2026-12-29

- Restored the Mobile Data tile in Control Center and cellular signal bars on the lock screen on Omarchy A Edge. If the screen was locked during the update, unlock it once to load the controls.
- Control Center releases touch input as soon as it starts closing. We checked the layout at 24 screen sizes and orientations, including both orientations of the iPhone 8 Plus.
- The device packages support the previous desktop too. They check each supported set of shell files together and keep the stock controls on an unknown version.

## [0.2.1](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.1) — 2026-12-29

- Messages and Contacts now use a continuous two-pixel divider in wide windows. It stays visible beside the message composer on iPads and landscape iPhones in light and dark themes.
- Phone uses smaller circles in landscape for the dialer and in-call keypad. The full touch areas remain available. The tab bar no longer freezes when the phone rotates back to a 414-pixel portrait view.
- The [gallery](docs/gallery/) and [visual guide](https://github.com/BLTs-Ice/phone-suite/releases/download/v0.2.1/Phone-Suite-0.2.1.pdf) now show the Omarchy A top bar with signal strength and a 3G or 4G label. The sensor cutouts on all seven notched iPhone models now follow the inside edge of the glass.
- Tests check the divider after rotation, including its contrast at the bottom of a conversation. The upgrade test can now start from a previous tablet package.

## [0.2.0](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.0) — 2026-12-29

- One [installer](README.md#install) reads the iPhone or iPad device tree and selects the matching `aarch64` or `armv7h` package before downloading it. Both editions have their own update feeds for each architecture.
- The iPad edition includes Messages, Contacts, Mobile Data and an SMS service. It omits the dialler, call agent, recording tools, voice helper and call audio dependencies. On an iPad with an older combined installation, run the installer once to switch editions and keep your data.
- Messages and Contacts keep the list beside the selected item in wide windows, including iPhone Plus in landscape. Rotating preserves the current selection and message draft. Compact call controls and a shorter Control Center layout fit small phones.
- The signal indicator follows the provider and device profile. On iPad the SIM PIN and PUK controls stay in Mobile Data. Voice settings remain on iPhone.
- Added [themed screenshots](docs/gallery/), a [device list](docs/devices.md) and an [illustrated guide](https://github.com/BLTs-Ice/phone-suite/releases/download/v0.2.0/Phone-Suite-0.2.0.pdf). Installer, layout and isolated desktop tests cover both editions. ARMv7 tests ran under emulation. The [hardware tests](#hardware-tests) below are from earlier releases.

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