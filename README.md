# Phone Suite

Calls, SMS, contacts and mobile data for iPhone and cellular iPad on **Omarchy A**. One installer selects the device and the 32-bit or 64-bit package.

[Install](#install) · [Device list](docs/devices.md) · [Hardware tests](#tested-on-hardware) · [Gallery](docs/gallery/) · [Visual guide (PDF)](https://github.com/BLTs-Ice/phone-suite/releases/download/v0.2.5/Phone-Suite-0.2.5.pdf) · [Changelog](CHANGELOG.md)

[![Phone Suite on an iPhone and a cellular iPad in two Omarchy themes](docs/gallery/cover.png)](docs/gallery/)

| Device | Installed by the same script | Package |
| --- | --- | --- |
| iPhone | Phone, Messages, Contacts, Mobile Data, signal indicator and a call and SMS agent | `phone-suite` |
| Cellular iPad | Messages, Contacts, Mobile Data, signal indicator and an SMS service | `phone-suite-tablet` |

Both packages are available for `aarch64` and `armv7h`. The tablet package omits Phone, its launcher, call service, voice helper and recording tools. **Network features need a [compatible modem service](#connect-the-modem), SIM and carrier.** Emergency calling is unsupported.

The Mobile Data panel distinguishes LTE connectivity from VoLTE registration. A connection ID (CID) conflict describes the last reported VoLTE attempt, not a loss of 4G data. Older providers without diagnostics show a general registration status.

## Install

Run this in a terminal as your desktop user on Omarchy A. Finish any active call first. The default setup requests mobile data when supported. On iPhone it also requests VoLTE and Wi-Fi Calling. Carrier charges may apply, including roaming.

```sh
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone-suite/main/install.sh | bash
```

To install or update the apps and keep your modem preferences, use the same installer with `--apps-only`.

```sh
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone-suite/main/install.sh | bash -s -- --apps-only
```

**Moving an iPad from an earlier combined package?** Run the installer once with `--apps-only`. Accept pacman’s request to replace `phone-suite` with `phone-suite-tablet`. The old in-app updater follows the original iPhone feed. After the switch, use `phone-suite-update` on the tablet.

The [script](install.sh) reads the device tree and the architecture reported by pacman before fetching a package. If the family or architecture is unknown, it stops. It verifies the SHA-256 digest, package name and version, then asks pacman to install the matching package. Enter your password at the local sudo prompt. Setup makes no calls and sends no SMS.

- Pacman asks before replacing earlier standalone packages. Accept each replacement to continue.
- The installer moves conflicting local builds into `~/.local/state/phone-suite/replaced-<date>`. Your contacts, conversations, call history and settings stay in place.
- Run `phone-suite-setup --apps-only` to restore a missing bar widget. Existing placements are preserved. Use `phone-suite-setup --cellular` to request supported network preferences and report missing provisioning or a locked SIM.

## Update

On iPhone, open **Phone → Settings → Update**, check the release notes and tap **Update**. Enter your password at the system prompt, then choose **Restart app**. Reopen Contacts and Messages if they were running. **Check for updates automatically** enables a daily check with a notification. You decide when to install.

On iPad or iPhone, run `phone-suite-update` as your desktop user. Use `phone-suite-update check` to check without installing. Updates follow the [latest stable release](https://github.com/BLTs-Ice/phone-suite/releases/latest) for the installed edition and architecture. They preserve user data and modem preferences. Close any active call before updating.

If the screen was locked during the update, unlock it once to load the updated controls. To check the running desktop, use `omarchy-shell phone.suite status`. The result is `ready` when the Mobile Data module is loaded.

Local transcription and assistant features from the 0.1.16.2 preview remain on the development branch. Development builds are on [phone-suite-dev](https://github.com/BLTs-Ice/phone-suite/tree/phone-suite-dev). See the [releases page](https://github.com/BLTs-Ice/phone-suite/releases) for pre-release instructions.

### Manual installation

Use `pacman-conf Architecture` to identify your system. Download the matching file and `SHA256SUMS-0.2.5` from [v0.2.5](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.2.5).

| System | iPhone | Cellular iPad |
| --- | --- | --- |
| `aarch64` | `phone-suite-0.2.5-1-aarch64.pkg.tar.zst` | `phone-suite-tablet-0.2.5-1-aarch64.pkg.tar.zst` |
| `armv7h` | `phone-suite-0.2.5-1-armv7h.pkg.tar.zst` | `phone-suite-tablet-0.2.5-1-armv7h.pkg.tar.zst` |

In the download directory, replace the example filename below with the file for your device.

```sh
file=phone-suite-tablet-0.2.5-1-aarch64.pkg.tar.zst
grep -F "  $file" SHA256SUMS-0.2.5 | sha256sum -c - &&
  sudo pacman -U "./$file" &&
  phone-suite-setup --apps-only
```

### Remove Phone Suite

Run `sudo pacman -R phone-suite` on iPhone or `sudo pacman -R phone-suite-tablet` on iPad. Sign out and back in if the old controls remain. Personal files, the separate modem service and its preferences stay in place. Turn off mobile data first if you no longer want it.

## Supported features

### [Phone](components/phone) on iPhone

| Feature | What you can do |
| --- | --- |
| Voice calls | Dial a number or a contact, answer or decline incoming calls, end a call and see recent and missed calls. Phone supports one call at a time. |
| National numbers | Dial in your usual home format. A compatible modem service can ask Phone to use your SIM’s home country. International numbers, short codes and service codes keep their prefixes. |
| VoLTE and Wi-Fi Calling | Make and receive calls over LTE or Wi-Fi. The call screen shows the active connection when the provider reports it. Switching between the two during a call depends on the provider and carrier. |
| In-call controls | Mute the microphone, switch between the earpiece and speaker, and send keypad tones (DTMF). The speaker path supports echo cancellation with compatible audio hardware. |
| [Call recording](components/phone/README.md#recording) | Tap **Record** during a call or use **Settings → Call recording** for all calls, selected contacts or exceptions. Automatic recording is off by default. |
| Playback | Open **Recents → Recordings** or a contact’s card. Skip ten seconds, play at 1.5× or 2×, save a copy to Downloads or delete a recording. |
| Ringtones and alerts | Choose a built-in ringtone or import an audio file. Receive incoming and missed call notifications. |
| SIM security | Unlock with a PIN or PUK, change the PIN and turn PIN protection on or off when the provider supports it. Never guess a PUK. |
| [Proximity sensor](components/phone/README.md#at-the-ear) | Block accidental touches at your ear. Turning the display off also requires desktop power support. |
| Settings | Choose the language for Phone, Contacts and Messages, and [update the whole suite](#update) from Phone. |

Recording needs compatible PipeWire or PulseAudio call streams. Files are stored locally in Opus format. **Get consent before recording.** Phone does not announce recording to the other person.

### Messages, Contacts and Mobile Data

| Component | Features |
| --- | --- |
| [Messages](components/messages) | Send and receive SMS, search conversations by contact, retry failed messages and see delivery reports when available. The composer estimates the number of SMS parts for GSM and Unicode text. |
| [Contacts](components/contacts) | Search by name, company or number. Edit contact cards, add photos, import vCards and preview selected SIM contacts. Start a message from a card. On iPhone, make calls and play recordings too. |
| [Mobile Data](components/mobile-data) | Check signal and technology, toggle data and set a 2G, 3G or 4G limit. iPhone also offers VoLTE and Wi-Fi Calling separately. Manage a locked SIM in Phone on iPhone or in Mobile Data on iPad. |

SIM contact import requires provider support. It skips duplicates and discards an open preview if the SIM changes. Mobile Data shows only the controls reported by the service and allowed by the device profile.

## Device support

The [device list](docs/devices.md) covers the 21 iPhone and 21 cellular iPad models for which Orchard builds an Omarchy A desktop at the linked revision. It distinguishes image availability from installation and modem support. Local contacts and saved messages work offline. Calls require compatible audio routing. The iPad edition can use SMS if the provider and SIM allow it.

We tested the 0.2.2 shell changes on two Intel iPhone 8 Plus devices running Omarchy A Edge. Both loaded the Mobile Data module after unlock and kept their modem preferences. The [offline tests](#test-an-edge-image-offline) also cover ARM64 desktop sessions and ARMv7 emulation. The calls and messages in the table below were tested on earlier releases. Provider reports cover the modem service alone.

### Tested on hardware

| Device | What was verified | Scope |
| --- | --- | --- |
| iPhone 8 Plus, Intel (D211) | Installation and setup, ringtones, 2G calls, SMS, VoLTE, Wi-Fi Calling and the Mobile Data panel. Separate modem tests confirmed LTE data. | [Earlier app tests](CHANGELOG.md#hardware-tests) and [provider tests](https://github.com/BLTs-Ice/cellular/blob/b0c0dad23700acfa036ae239d88c9ff8c563212e/README.md#what-has-been-tested) |
| iPhone 7, Intel (D101) | A contributor verified modem startup, SIM detection and mobile data, including disconnecting and reconnecting. Phone Suite was tested in simulation. | [Provider only](https://github.com/BLTs-Ice/cellular/pull/4) |
| iPhone XR (N841) | The provider started the modem, registered on LTE and sent a text to the same SIM. Mobile data remains unverified. The current provider has no call support on this model. | [Partial provider test](https://github.com/BLTs-Ice/cellular/blob/b0c0dad23700acfa036ae239d88c9ff8c563212e/README.md#what-has-been-tested) |

### Expected support and limits

| Device | What to expect |
| --- | --- |
| iPhone 7 Plus, Intel (D111) | Same XMM7360 provider family as D101. Setup and app integration passed in simulation. Physical testing is still needed. |
| iPhone 8, Intel (D201) | The XMM7480 profile includes data, voice and IMS. The app passed a simulated provider test. Physical testing is still needed. |
| iPhone X, Intel (D221) | An XMM7480 profile exists. Data and SMS need hardware tests. Calls require kernel audio support that the current port lacks. |
| iPhone 6 (N61), Qualcomm iPhone 7 (D10) and other ARM64 devices | Bring a compatible provider for the modem. We exercised N61 and D10 identifiers with simulated services. The Intel profiles apply only to Intel modems. |

We also tested a model absent from the device list. On both that model and N61, a running Phone agent discovered a simulated service without any Intel software. The [offline tests](#test-an-edge-image-offline) check requests and responses. Real network traffic, call audio and carrier registration require a separate hardware test.

**Emergency calling is unsupported.** Keep a working phone available for emergencies. See [Phone's network limitations](components/phone/README.md#hardware-and-network-support).

## Desktop controls

Open **Mobile Data → Signal** to see the current network name. If the modem service does not supply a name, the panel shows the radio technology or the existing no-signal message. The name can change while roaming. On iPhone, “WiFi” beside the name means Wi-Fi Calling is registered. During a call the label follows the reported call connection.

Tap **Mobile Data** in Control Center to switch data on or off. Hold the tile to open the network settings. The top bar and lock screen show the signal and connection type reported by the provider. With a mouse, click the signal bars to open the panel. The phone edition notifies you of missed calls. Both editions notify you of new texts. **Answering a call still requires unlocking the session.**

The [current Omarchy A shell](https://github.com/OrchardLinux/omarchy-a/tree/86a513d7f456857497103816f85a0d437eecd04b/desktop/shell) shows the torch on supported iPhones. The shortcuts fit in two rows with or without the torch. Device packages also support the [previous Edge layout](https://github.com/OrchardLinux/omarchy-a/tree/98c4209ffe2dd78ee6353dba0fd3e4c77b21c256/desktop/shell) and the [earlier layout](https://github.com/OrchardLinux/omarchy-a/tree/c7b732b9128c90419fb51db8053d6e664dd5d4d3/desktop/shell). Each supported revision must match a complete set of three QML files. If an update introduces an unknown set, the stock controls take over and the top bar popup remains available with a mouse. Setup waits for an unlocked session before refreshing the desktop.

## Preview

On iPhone Plus in landscape and on large iPad windows, the list stays on the left and the selected contact or conversation opens on the right. The layout switches at 720 logical pixels of available width. Turning the device keeps the selection and unsent text.

| Contacts | Messages |
|:---:|:---:|
| <img src="docs/gallery/tokyo-night/contacts-768x432.png" width="424" alt="Contacts in landscape on iPhone Plus"> | <img src="docs/gallery/tokyo-night/messages-768x432.png" width="424" alt="Messages in landscape on iPhone Plus"> |

[See the apps, icons and Mobile Data in three themes](docs/gallery/) · [Download the 54-page PDF](https://github.com/BLTs-Ice/phone-suite/releases/download/v0.2.5/Phone-Suite-0.2.5.pdf)

### Notifications

<img src="components/messages/docs/sms-banner.png" width="332" alt="Incoming text message"> <img src="components/phone/docs/missed-banner.png" width="332" alt="Missed call">

All previews use demo data.

## Languages

All four components follow Omarchy’s language setting and fall back to English. They include English, French, German, Italian, Portuguese, Russian, Spanish (Mexico) and Turkish. Browse the catalogs for [Phone](components/phone/src/i18n), [Contacts](components/contacts/src/i18n), [Messages](components/messages/src/i18n) and [Mobile Data](components/mobile-data/cellular/i18n).

## Connect the modem

If your provider already exposes the shared interface, setup uses it without starting a second service. The provider handles its own firmware, SIM, carrier access and call audio. A running call or SMS agent also detects a service that starts after login.

### Intel phones

Install a compatible kernel and [cellular-intel](https://github.com/BLTs-Ice/cellular). Use the [modem files](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#modem-files) and [activation ticket](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#activation-ticket) from that phone. Store the ticket once with `sudo cellular provision FILE`. Setup checks the device profile and provisioning files before it starts the Intel service. It never enters a PIN or PUK.

- Intel iPhone 7 and 7 Plus require a provider with [XMM7360 profiles](https://github.com/BLTs-Ice/cellular/tree/b0c0dad23700acfa036ae239d88c9ff8c563212e/devices) and ICE16 files.
- Intel iPhone 8, 8 Plus and X use XMM7480 profiles and ICE17 files. See [device support](#device-support) for audio limits.
- For a locked SIM, open **Phone → Settings → SIM security**. After unlocking, rerun `phone-suite-setup --cellular` if you want setup to enable the supported preferences. A saved VoLTE or Wi-Fi Calling preference does not guarantee registration with your carrier.

If you are moving from a board-specific service, review the [profile migration notes](components/phone/docs/modems.md#intel-package-upgrades). Image builders using this provider should include `cellular-intel aarch64` in the image package list.

### Other providers

When the installer recognises the device family, the agents can discover a provider on an unlisted board using this interface.

| Interface | Used for |
| --- | --- |
| [`/run/cellular/control.sock`](components/phone/docs/modems.md#command-and-event-protocol) | The user agent subscribes with `events all`. The iPad agent only handles SMS and radio state. |
| [`/run/cellular/status.json`](components/mobile-data/README.md#provider-contract) | The panel reads hardware state, connection, preferences and capabilities. |
| `/usr/bin/cellular` | Setup reads `status`. The panel and setup request data, network limits and IMS preferences. |

Report `calls`, `sms`, `data`, `networks`, `volte` and `wifi_calling` in the `capabilities` object. Older services that omit `calls` and `sms` keep both features. An SMS-only service should explicitly disable the other features. SIM PIN controls and SIM contacts are separate capabilities.

Cellular Intel handles national numbers itself. A provider that needs Phone to expand them can send `national_dialing: false` in its live capabilities and provide the SIM’s two-letter home country. See the [dialling protocol](components/phone/docs/modems.md#national-dialling) and the [network name interface](components/mobile-data/README.md). The package keeps the numbering tables on the device. This update leaves the modem service, its preferences and carrier registration unchanged.

A kernel driver, a QMI device or a custom command-line tool alone needs an adapter to this interface. See the [modem setup guide](components/phone/docs/modems.md) and the [simulated provider](tests/edge/provider.py).

## Build from source

Download the [source ZIP](https://github.com/BLTs-Ice/phone-suite/archive/refs/heads/main.zip) or clone the repository. Both include the four components without submodules.

Use a native Linux system with Python 3.11+, Git, CMake, Rust 1.88 or later with Cargo, a C++17 compiler, Make, pkg-config, D-Bus, Qt 6 Base, Declarative, SVG, Image Formats and an SQLite Qt driver. The optional D211 call audio helper uses ALSA, libpulse, libsystemd and webrtc-audio-processing-1. Recording calls also uses libsndfile. The panel tests use the Qt tools under `/usr/lib/qt6/bin` on Arch Linux.

```sh
./suite verify
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach 86a513d7f456857497103816f85a0d437eecd04b
```

The [component lock](components.lock) records the upstream commit and original tree digest (`upstream_sha256`) for each component. The `sha256` value covers the source in this repository, including the suite’s changes.

Build both editions on an `aarch64` or `armv7h` Arch Linux system with `base-devel`. Run makepkg as an ordinary user.

```sh
./suite device ../omarchy-a -j 2
(cd out/device-0.2.5 && makepkg)
(cd out/tablet-0.2.5 && makepkg)
for pkg in out/{device,tablet}-0.2.5/*.pkg.tar.zst; do
  python3 tests/check_device.py "$pkg"
done
```

For an ARMv7 cross-build, pass `--armv7h /path/to/toolchain.cmake /path/to/emulator` to `./suite device`. Provide the Rust target `armv7-unknown-linux-gnueabihf`, a hard-float ARMv7 sysroot with matching Qt host tools and an emulator that can run the test binaries with a private session bus. Preserve the locale that CTest sets for each test. This writes recipes to `out/armv7h/`. Use an ARMv7 Arch configuration for makepkg. The build checks ELF class, machine and hard-float flags.

Each package has its own update file. Run `packaging/device/make-update PACKAGE` to print its metadata. The 64-bit iPhone keeps `update.json` for existing installations. The other files are `update-armv7h.json`, `update-tablet-aarch64.json` and `update-tablet-armv7h.json`.

### Optional image overlays for builders

```sh
./suite package ../omarchy-a -j 2
./suite panel ../omarchy-a
python3 tests/check_package.py out/phone-suite-0.2.5-$(uname -m).tar.gz out/mobile-data-0.2.5-any.tar.gz
```

Use the tablet device package above for an iPad installation. The `package` command verifies [the four source snapshots](components.lock), runs tests and builds a combined staging archive under `out/`. The optional `panel` command runs the panel tests and builds just Mobile Data. Both use temporary copies of the pinned desktop sources. They leave the checkout and the running desktop intact.

Each archive is an **image staging overlay for the pinned Omarchy A revision**. Extract it into an empty directory and merge the contents of `phone-suite/` or `mobile-data/` into the image staging tree. Choose one overlay. Copying it over a running desktop can break package ownership. Rebuild when updating Omarchy A. Only the combined archive includes architecture-specific executables.

## Use one component

| Component | Can run on its own | Additional requirements |
| --- | --- | --- |
| [Phone](components/phone) | Dialer and local history | The user agent and a modem service handle calls. The optional D211 voice helper also needs duplex PCM. |
| [Contacts](components/contacts) | Local address book and vCard import | The call and text actions open Phone and Messages when installed. |
| [Messages](components/messages) | Conversation viewer | Sending and receiving SMS requires a configured provider and the Phone agent or the iPad SMS agent. |
| [Mobile Data](components/mobile-data) | Standalone shell plugin | The bar, lock screen and Control Center read the modem's status. Controls appear when the provider reports hardware. |

The component READMEs also describe older, separately released ARM64 packages. Use the [suite installer](#install) for device selection and the current builds. Each of the three applications includes a `bin/build` and a `bin/test`. You can run them from the corresponding component directory. After building, run `bash tests/check-install` for a temporary installation check. Mobile Data integrates with Omarchy A using `python3 shell-patch.py --check PATH_TO_OMARCHY_A` and `python3 shell-patch.py PATH_TO_OMARCHY_A` from its own directory.

## Build separate Orchard packages

Use a clean [OrchardLinux/packages](https://github.com/OrchardLinux/packages) checkout and a disposable copy of the pinned Omarchy A source. Generate the local Arch recipes outside the suite checkout.

```sh
./suite recipes ../packages/packages
python3 tests/check_recipes.py
./suite prepare ../omarchy-a
```

The recipes include each app's exact sources and checksum. The generator refuses to replace existing recipes. `prepare` edits the disposable desktop checkout to integrate Mobile Data. The desktop package owns the shell files. For a layout with a single Wi-Fi item, the migration adds Mobile Data beside it and preserves an existing position or an explicit opt-out.

Add one line per desired application to `../omarchy-a/system/orchard-packages.txt`. For an ARM64 iPhone image, select all three as follows. For a 32-bit image use `armv7h`.

```text
contacts aarch64
messages aarch64
phone aarch64
```

Run `orchard build ../omarchy-a --platform apple-16k --packages ../packages`. The distribution checkout determines the channel. For an Edge image, use the Edge desktop package and matching repository inputs. The suite leaves kernel and channel selection to the distribution. Skip the combined overlay when building individual packages.

## Test an Edge image offline

After a native build, run the dialling checks against a private bus and simulated modem. These checks use `busctl` and the [example numbering data](tests/dialling/fixtures/NOTICE.md). They never contact a carrier.

```sh
cargo test --manifest-path components/phone/numbering/Cargo.toml --locked --target-dir out/numbering-tests
tests/dialling/run components/phone out/phone/phone full en_US.UTF-8
tests/dialling/run components/phone out/phone/phone full swaps
```

On ARM64 Linux with Bubblewrap, extract an Omarchy A image into a disposable directory. Pass the root containing `usr/` and `etc/`. Keep a clean copy for the upgrade simulations. For the desktop test use a copy with the matching device package installed, including its shell import links.

```sh
python3 tests/check_devices.py
tests/check-edge ../iphone-root
tests/check-edge ../iphone-root n61 --external
tests/check-edge ../iphone-root unlisted --external
tests/check-edge ../ipad-root j97 --external
tests/check-setup ../iphone-root
tests/check-setup ../ipad-root
phone=out/device-0.2.5/phone-suite-0.2.5-1-aarch64.pkg.tar.zst
tablet=out/tablet-0.2.5/phone-suite-tablet-0.2.5-1-aarch64.pkg.tar.zst
old=../phone-suite-0.1.15-1-aarch64.pkg.tar.zst
old_tablet=../phone-suite-tablet-0.2.2-1-aarch64.pkg.tar.zst
tests/check-installer ../iphone-root "$phone"
tests/check-installer ../ipad-root "$tablet"
tests/check-upgrade ../clean-root "$phone" "$old"
tests/check-upgrade ../clean-root "$tablet" "$old"
tests/check-upgrade ../clean-root "$tablet" "$old_tablet"
tests/check-update ../clean-root "$phone" "$old"
tests/check-update ../clean-root "$tablet" "$old_tablet"
```

The default desktop test uses the image’s Intel client. External mode hides the Intel service and substitutes a separate provider. The test uses a private session bus, temporary home, simulated modem and headless Wayland display. It exercises window activation, SMS in both directions, data and network settings, SIM security and the bar. The iPhone test also checks synthetic calls and IMS preferences. The tablet test checks that voice methods are absent. The package tests measure Control Center cells in both orientations.

The installer tests reject corrupt downloads and downgrades. The upgrade test runs pacman in a private namespace and compares contact files, conversations, call history and settings. Without an older package, `check-update` simulates a previous version in the private pacman database to exercise a new edition’s update feed. Live registration, network traffic, SMS and audio need hardware tests.

## Licenses

The iPhone build includes [numbering data and Rust libraries](components/phone/numbering/LICENSE.numbering) under Apache 2.0 and MIT. The tablet messaging service omits these libraries.

Each snapshot retains its own license. Phone, Contacts and Messages use MIT. The suite tooling and the Mobile Data integration use GPL-2.0-or-later. The shell files come from [Omarchy A](https://github.com/OrchardLinux/omarchy-a/tree/86a513d7f456857497103816f85a0d437eecd04b) with the [shell license](LICENSE.shell) included. Omarchy A itself is distributed under GPL-2.0-or-later.