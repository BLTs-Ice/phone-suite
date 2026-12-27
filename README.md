# Phone Suite

Phone Suite brings calls, SMS, contacts and mobile data controls to Omarchy A. The [ARM64 device package](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.14) installs on a running system. The [source ZIP](https://github.com/BLTs-Ice/phone-suite/archive/refs/heads/main.zip) includes all four components without submodules.

## Which phones can use it?

The device package targets **ARM64 Omarchy A**. Contacts, saved conversations and call history work offline. Live features depend on a running [modem service](#connect-the-modem), its audio support and your carrier.

The current source accepts a compatible service even on a model added after the suite was built. For example, an iPhone 6 port can supply calls, SMS, data, VoLTE and Wi-Fi Calling without a new Phone Suite build. Each feature can be enabled separately. We tested that interface with a simulated iPhone 6 and a made-up board. Our physical test device is an Intel iPhone 8 Plus. The published 0.1.14 package predates the automatic fallback for unlisted boards.

## Install or update on a phone

In a terminal on an **ARM64 Omarchy A** phone, run this as your desktop user. It installs Contacts, Messages, Phone and Mobile Data in one pacman transaction. **On a provisioned phone the default setup turns on mobile data, VoLTE and Wi-Fi Calling where supported. Your carrier may charge for data, including roaming.** The installer places no calls and sends no SMS.

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone-suite/main/install.sh | bash
```

To leave the modem and its preferences untouched, use this command instead.

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/phone-suite/main/install.sh | bash -s -- --apps-only
```

The [installer](install.sh) checks the pinned SHA-256 digest, package name and version before asking pacman to install it. Enter your password only at the local sudo prompt. Setup enables the Phone agent and, on the D211 with a baseband sound path, the legacy call audio helper. Running it again checks the installed version and repeats setup. Use `--apps-only` to preserve settings you turned off.

- **Top bar** — The signal bars beside Wi-Fi appear once the modem is running. The network label appears while mobile data is connected. Omarchy A ignores taps of a finger on its status icons. With a mouse, click the bars for the Mobile Data panel.
- **Control Center** — Swipe down from the upper right. Tap Mobile Data to turn data on or off. Hold it for network mode, VoLTE and Wi-Fi Calling. In landscape the three connection buttons share a row.
- **Lock screen** — The signal indicator is read-only. The desktop can hide it when space beside a notch is limited.

On a provisioned phone, setup can start the installed Intel service if that has a [profile](https://github.com/BLTs-Ice/cellular/tree/main/devices) for the phone. It needs a compatible kernel, the device's own [modem files](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#modem-files), its [activation ticket](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#activation-ticket) and a ready SIM. Setup finds modem files provisioned by hand and those copied by the system's installer. The ticket has to be stored once with `sudo cellular provision FILE`. Setup never enters a PIN or PUK. If prompted, unlock the SIM in Phone's settings and rerun `phone-suite-setup`. Enabled calling preferences and actual carrier registration are reported separately. Wi-Fi Calling needs a suitable Wi-Fi connection.

Version 0.1.14 lets the cellular service start an Intel iPhone 7 or 7 Plus modem when its PCI slot is powered off. On these phones, Mobile Data now opens SIM settings in Phone when the SIM is locked. Both changes were tested with simulated devices. They require a [Cellular provider with the XMM7360 profiles](https://github.com/BLTs-Ice/cellular/tree/b0c0dad23700acfa036ae239d88c9ff8c563212e) and the phone's own modem files and activation ticket.

Version 0.1.13 draws bold letters whole on the iPhone 8 Plus.

Version 0.1.12 updates itself from Phone's settings and lets you choose the language of Phone, Messages and Contacts there.

Version 0.1.11 records calls: with **Record** on the call screen or, once you choose it in Phone's settings, by itself. **In many places, recording a call without the consent of the other side is a crime.** [How recording works](components/phone/README.md#recording) has the details. It is made for Omarchy A Edge `fd0d458` of 27 December 2026. On another version the Mobile Data tile in Control Center can be missing.

Version 0.1.10 draws the app icons right after installation, turns the screen off while the phone is at the ear and imports `.vcf` files on Omarchy A. The ear screen needs a kernel that offers the proximity sensor and, to turn the panel itself off, an Omarchy A whose power service knows the request. No release has either yet. Phone changes nothing without a sensor and only shows a black cover without the service. [What the ear screen needs](components/phone/README.md#at-the-ear) has the details.

Setup finds the modem and its files for providers from [d7d9fb9](https://github.com/BLTs-Ice/cellular/tree/d7d9fb9d5aa711d466e959a2e85e498e5708c83d) on. Installation and setup of 0.1.9 were tested with that provider on an iPhone 8 Plus. We have not tested the suite on other physical phones.

Version 0.1.8 was tested on an iPhone 8 Plus with Omarchy A Edge `ac4d5bb` and the [Intel provider at 8873ba6](https://github.com/BLTs-Ice/cellular/tree/8873ba67f05cde1b6c10b25eda4718de273d76e4): a 2G call, ringtones and settings. SMS, calls over VoLTE and Wi-Fi and the Mobile Data panel were tested with `a7f40b9`, the version before it. The sources follow the provider's [app interface](https://github.com/BLTs-Ice/cellular/blob/main/docs/integration.md#writing-a-phone-app). Providers from [8989e14](https://github.com/BLTs-Ice/cellular/tree/8989e14bace1788db8744005a2ebe4390fc13520) on work too, tested against a simulated modem only. The Control Center tile needs a desktop whose files this version knows. SIM controls and contact import depend on provider support. Local contacts work offline.

### Update

From 0.1.12 on, open **Phone → Settings → Update**. It shows whether there is a newer version and what is new, and installs it after you enter your password. `phone-suite-update` does the same in a terminal. The program that installs runs as root, takes no instructions from the app and installs nothing but the newest release of this repository, after checking its SHA-256 digest, name and version. Your modem settings stay as they are.

For older versions, run the installation command again. The installer looks for an older version first and updates it, or installs Phone Suite if there is none. **Contacts, messages, call history, your own ringtones and settings are kept.** They are in your home directory, in `~/.local/share/contacts`, `~/.local/share/phone` and `~/.config/phone`, and neither the installer nor the package writes there.

- **Single apps.** Phone Suite replaces the packages `phone`, `messages`, `contacts` and `mobile-data`. pacman asks before it removes each of them. Answer `y`. If you only press Enter, nothing changes.
- **Apps built into `~/.local`.** They would hide the new ones. The installer moves these programs, not their data, to `~/.local/state/phone-suite/replaced-<date>`.
- **Open windows** run the old version until you close them. The installer names them.

### Manual installation

Download `phone-suite-0.1.14-1-aarch64.pkg.tar.zst` and `SHA256SUMS-0.1.14` from the [release](https://github.com/BLTs-Ice/phone-suite/releases/tag/v0.1.14). In the download folder, run

```sh
grep -F '  phone-suite-0.1.14-1-aarch64.pkg.tar.zst' SHA256SUMS-0.1.14 | sha256sum -c - &&
sudo pacman -U ./phone-suite-0.1.14-1-aarch64.pkg.tar.zst &&
phone-suite-setup
```

Use `phone-suite-setup --apps-only` to restore a missing bar widget without changing modem settings. Existing placements are preserved. `phone-suite-setup --cellular` reports an error if provisioning or the SIM is unavailable.

### Desktop compatibility

Phone Suite supplies separate QML components for the tested desktop. Pacman owns the additions. The original Control Center, lock screen, and user configuration files stay in place. An Omarchy A package update rechecks the three upstream files. If they change, the original desktop components take over. Mobile Data is missing from Control Center then, and only a mouse opens the panel from the top bar, until Phone Suite supports the new desktop. Setup requests a single in-process refresh only if needed on an unlocked desktop. A locked desktop can finish loading the changes after unlock.

To uninstall the apps, run `sudo pacman -R phone-suite`. Start a new desktop session if the old UI is still in memory. Removing the suite leaves personal data and the separate modem service and its preferences in place. Turn off mobile data first if you no longer want it.

## What’s included

- [Phone](https://github.com/BLTs-Ice/phone) shows the active VoLTE or Wi-Fi Calling transport when available. Its settings hold the ringtone and SIM security: PIN entry, enabling, changing and disabling the PIN, and PUK recovery. Only enter codes you know. Incorrect attempts can permanently block the SIM. At the ear a black cover keeps the cheek from pressing buttons, on a phone whose proximity sensor the kernel offers. Its agent handles calls, SMS and SIM insertion and removal notifications.
- [Messages](https://github.com/BLTs-Ice/messages) shows SIM availability and sends texts through the Phone agent. Both apps lead to SIM security when the card is locked.
- [Contacts](https://github.com/BLTs-Ice/contacts) previews and imports selected SIM contacts into the local address book. It also imports `.vcf` files from the home folder, Downloads, Documents and plugged-in disks. It skips duplicates and cancels stale previews when the SIM changes.
- [Mobile Data](https://github.com/BLTs-Ice/mobile-data) shows signal strength and provides data, network and IMS controls. While the SIM is locked it leads to Phone.

Starting with 0.1.5, [Camera](https://github.com/BLTs-Ice/camera) ships separately. Upgrading the suite leaves independently installed apps alone.

The Intel iPhone 7 and 7 Plus need a [Cellular](https://github.com/BLTs-Ice/cellular) package with the XMM7360 profiles, a compatible kernel and the phone’s own ICE16 files and activation ticket. The service powers up the modem slot when setup starts it. The XMM7480 on A11 iPhones uses the same service. Calls, mobile data and SMS require a separate [modem provider](components/phone/docs/modems.md), a compatible kernel and a configured SIM. This bundle contains no carrier credentials, Apple firmware, calibration or personal data.

When upgrading to `cellular-intel`, install Phone and Mobile Data together from this source revision. Earlier bundles used a board-specific socket and SMS directory. See the [profile migration notes](components/phone/docs/modems.md#intel-package-upgrades) before restarting the Phone agent.

## Preview

| [Phone](components/phone) | [Contacts](components/contacts) | [Messages](components/messages) |
|:---:|:---:|:---:|
| <img src="components/phone/docs/call-controls.png" width="200" alt="Call controls"> | <img src="components/contacts/docs/card.png" width="200" alt="Contact details"> | <img src="components/messages/docs/screenshot.png" width="200" alt="SMS conversation"> |

### [Mobile Data](components/mobile-data)

<img src="components/mobile-data/docs/mobile-4g.png" width="324" alt="Mobile Data with VoLTE and Wi-Fi Calling"> <img src="components/mobile-data/docs/mobile-3g.png" width="324" alt="Data controls for a modem reporting only 2G and 3G">

The top bar and Control Center adapt to the device profile and the provider's reported capabilities. The two examples use simulated radio support. They do not imply support for an untested iPhone.

### Notifications

<img src="components/messages/docs/sms-banner.png" width="332" alt="Incoming text message"> <img src="components/phone/docs/missed-banner.png" width="332" alt="Missed call">

All previews use English demo data.

## Languages

All four components follow Omarchy’s language setting and fall back to English. They include English, French, German, Italian, Portuguese, Russian, Spanish (Mexico) and Turkish. Browse the catalogs for [Phone](components/phone/src/i18n), [Contacts](components/contacts/src/i18n), [Messages](components/messages/src/i18n) and [Mobile Data](components/mobile-data/cellular/i18n).

## Build from source

Use a native Linux system with Python 3.11+, Git, CMake, a C++17 compiler, Make, pkg-config, D-Bus, Qt 6 Base, Declarative, SVG, Image Formats and an SQLite Qt driver. The optional D211 call audio helper uses ALSA, libpulse, libsystemd and webrtc-audio-processing-1. Recording calls also uses libsndfile. The panel tests use the Qt tools under `/usr/lib/qt6/bin` on Arch Linux.

```sh
./suite verify
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach fd0d458d9308a3d75ebc3678f2f0b7887ce68611
```

Build the native package on an aarch64 Arch Linux host with `base-devel`. Run makepkg as an ordinary user.

```sh
./suite device ../omarchy-a -j 2
(cd out/device-0.1.14 && makepkg)
python3 tests/check_device.py out/device-0.1.14/phone-suite-0.1.14-1-aarch64.pkg.tar.zst
```

### Optional image overlays for builders

```sh
./suite package ../omarchy-a -j 2
./suite panel ../omarchy-a
python3 tests/check_package.py out/phone-suite-0.1.14-$(uname -m).tar.gz out/mobile-data-0.1.14-any.tar.gz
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

## Connect the modem

Any service that implements the shared interface can use the same package. Start the provider for the device first. Setup recognizes the shared socket even when the service has a different unit name. It leaves that provider in charge of its own firmware, SIM and audio.

| Service interface | Used for |
| --- | --- |
| [`/run/cellular/control.sock`](components/phone/docs/modems.md#command-and-event-protocol) | Phone subscribes with `events all` and handles calls and SMS for the desktop. |
| [`/run/cellular/status.json`](components/mobile-data/README.md#provider-contract) | The panel reads hardware state, connection, preferences and capabilities. |
| `/usr/bin/cellular` | Setup reads `status`. The panel and setup use the commands for data, network selection and IMS advertised by the service. |

Report `capabilities.calls`, `sms`, `data`, `networks`, `volte` and `wifi_calling` in the capability object. For example, an SMS-only service should set `calls`, `data`, `volte` and `wifi_calling` to `false`, `networks` to `[]` and `sms` to `true`. Older services that omit the calls and SMS flags keep both operations. SIM PIN controls and SIM contacts are separate features. A kernel driver or a custom command-line tool alone needs an adapter to this interface. See the [offline example service](tests/edge/provider.py) for sample messages.

An iPhone with an Intel modem also needs a compatible kernel, the separate `cellular-intel` recipe, the device's own modem files and activation ticket, and a provisioned SIM. When using that provider, include `cellular-intel aarch64` in the image package list. The panel reads `/run/cellular/status.json` and invokes `/usr/bin/cellular`. Phone connects to `/run/cellular/control.sock` and shares the local contact book with Messages and Contacts.

Follow the [modem setup guide](components/phone/docs/modems.md) before starting the Phone agent. The staging archives leave the modem service and user units disabled. The native installer runs setup automatically and can request a mobile data connection.

## Test an Edge image offline

On a native ARM64 Linux host with Bubblewrap, unpack the image's `rootfs.tar.zst` into a fresh directory. Use an image with the three apps and the panel. Pass the directory containing the extracted `usr/` and `etc/` to the test. The default test uses the packaged Intel client and checks SIM contact pagination. The `--external` test hides the Intel service and profiles and substitutes an independent client without SIM contact support.

```sh
tests/check-edge ../unpacked-root
tests/check-edge ../unpacked-root n61 --external
tests/check-edge ../unpacked-root unlisted --external
# For the native package, also test shell registration and the provisioning guard.
tests/check-setup ../unpacked-root
tests/check-installer ../unpacked-root out/device-0.1.14/phone-suite-0.1.14-1-aarch64.pkg.tar.zst
tests/check-upgrade ../unpacked-root out/device-0.1.14/phone-suite-0.1.14-1-aarch64.pkg.tar.zst ../phone-suite-0.1.10-1-aarch64.pkg.tar.zst
tests/check-update ../unpacked-root out/device-0.1.14/phone-suite-0.1.14-1-aarch64.pkg.tar.zst ../phone-suite-0.1.13-1-aarch64.pkg.tar.zst
```

`check-update` updates from one package to the other the way Phone's settings do.

The test starts the image's programs with a blank home directory, a private session bus and a headless Wayland display. It opens all three applications, checks that the user agent changes the Phone and Messages screens and verifies that the three D-Bus launchers reuse their windows. It exercises the Mobile Data popup, Control Center, lock screen indicator, paginated SIM contact reads, a simulated SIM swap and a masked unlock. A local test socket checks command order and rejects duplicate requests. The setup test uses the image's plugin registry with an in-memory bar layout and substitutes for sudo and systemctl. It checks two provider formats, locked cards, active calls and repeated setup. The installer test simulates downloads and privileged commands. It rejects truncated or corrupt archives and older versions.

The optional second argument sets the simulated board. In external mode the agent starts first and rejects calls and messages while offline. The same process then discovers the provider. The test dials and ends a synthetic call, stores an outgoing and an incoming SMS, and switches data, network limits, VoLTE and Wi-Fi Calling against a private socket. It has no access to host devices or network interfaces. A hardware test is still needed for SIM registration, network traffic, calls, SMS and audio.

## Licenses

Each snapshot retains its own license. Phone, Contacts and Messages use MIT. The suite tooling and the Mobile Data integration use GPL-2.0-or-later. The shell files come from [Omarchy A](https://github.com/OrchardLinux/omarchy-a/tree/ac4d5bb8f896f656b20adf717e618c85e07993db) with the [shell license](LICENSE.shell) included. Omarchy A itself is distributed under GPL-2.0-or-later.
