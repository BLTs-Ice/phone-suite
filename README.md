# Phone Suite

Phone Suite brings calls, SMS, contacts and mobile data controls to Omarchy A. [Download the source ZIP](https://github.com/BLTs-Ice/phone-suite/archive/refs/heads/main.zip) for the three apps, the panel, translations, device profiles and tests. The archive includes all four components without submodules.

## What’s included

- [Phone](https://github.com/BLTs-Ice/phone) places calls. Its background agent handles calls and SMS.
- [Messages](https://github.com/BLTs-Ice/messages) displays conversations and sends texts through the Phone agent.
- [Contacts](https://github.com/BLTs-Ice/contacts) maintains the shared address book and works offline.
- [Mobile Data](https://github.com/BLTs-Ice/mobile-data) shows signal strength on the top bar and lock screen and provides network controls in Control Center.

Starting with 0.1.5, [Camera](https://github.com/BLTs-Ice/camera) ships separately. Upgrading the suite leaves independently installed apps alone.

For an Intel XMM7480 on an A11 iPhone, see [Cellular](https://github.com/BLTs-Ice/cellular) for the experimental driver and modem service. Calls, mobile data and SMS require a separate [modem provider](components/phone/docs/modems.md), a compatible kernel and a configured SIM. This bundle contains no carrier credentials, Apple firmware, calibration or personal data.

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

## Build a combined package

Use a native Linux system with Python 3.11+, Git, CMake, a C++17 compiler, Make, pkg-config, D-Bus, Qt 6 Base, Declarative, SVG, Image Formats and an SQLite Qt driver. The optional D211 call audio helper uses ALSA, libpulse, libsystemd and webrtc-audio-processing-1. The panel tests use the Qt tools under `/usr/lib/qt6/bin` on Arch Linux.

```sh
./suite verify
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach 60f317bf8cffee62025b5e6ad0df6dc7cc37a01b
./suite package ../omarchy-a -j 2
./suite panel ../omarchy-a
python3 tests/check_package.py out/phone-suite-0.1.5-*.tar.gz out/mobile-data-0.1.5-any.tar.gz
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

The D211 setup also needs a compatible kernel, the separate `cellular-intel` recipe, the device's own modem files and a provisioned SIM. When using that provider, include `cellular-intel aarch64` in the image package list. The panel reads `/run/cellular/status.json` and invokes `/usr/bin/cellular`. Phone connects to `/run/cellular/control.sock` and shares the local contact book with Messages and Contacts.

Follow the [modem setup guide](components/phone/docs/modems.md) before starting the Phone agent. The suite leaves the modem service and user units disabled. Installing the plugin never requests a mobile data connection.

## Test an Edge image offline

On a native ARM64 Linux host with Bubblewrap, unpack the image's `rootfs.tar.zst` into a fresh directory. Use an image with the three apps, the panel and the Intel client. Pass the directory containing the extracted `usr/` and `etc/` to the test.

```sh
tests/check-edge ../unpacked-root
```

The test starts the image's programs with a blank home directory, a private session bus and a headless Wayland display. It opens all three applications, checks that the user agent changes the Phone and Messages screens and verifies that the three D-Bus launchers reuse their windows. It drives the Mobile Data tile and page through Quickshell and the installed Rust client. A local test socket checks the command order and rejects duplicate requests.

The test has no access to host devices or network interfaces. A hardware test is still needed for SIM registration, network traffic, calls, SMS and audio.

## Licenses

Each snapshot retains its own license. Phone, Contacts and Messages use MIT. The suite tooling and the Mobile Data integration use GPL-2.0-or-later. The shell files come from [Omarchy A](https://github.com/OrchardLinux/omarchy-a/tree/60f317bf8cffee62025b5e6ad0df6dc7cc37a01b) with the [shell license](LICENSE.shell) included. Omarchy A itself is distributed under GPL-2.0-or-later.
