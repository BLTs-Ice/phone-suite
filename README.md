# Phone Suite

[Download all four components](https://github.com/BLTs-Ice/phone-suite/releases/latest) or [get the source ZIP](https://github.com/BLTs-Ice/phone-suite/archive/refs/heads/main.zip). Each download of the source contains the apps, the panel, the language files, the device profiles and the tests. No submodule checkout is needed.

| [Phone](components/phone) | [Contacts](components/contacts) | [Messages](components/messages) |
|:---:|:---:|:---:|
| <img src="components/phone/docs/call-controls.png" width="230" alt="Call controls"> | <img src="components/contacts/docs/card.png" width="230" alt="Contact details"> | <img src="components/messages/docs/screenshot.png" width="230" alt="SMS conversation"> |

### [Mobile Data](components/mobile-data)

<img src="components/mobile-data/docs/mobile-4g.png" width="324" alt="Mobile Data with VoLTE and Wi-Fi Calling"> <img src="components/mobile-data/docs/mobile-3g.png" width="324" alt="Data controls for a modem reporting only 2G and 3G">

The top bar and Control Center adapt to the device profile and the provider's reported capabilities. The two examples use simulated radio support. They do not imply support for an untested iPhone.

### Notifications

<img src="components/messages/docs/sms-banner.png" width="332" alt="Incoming text message"> <img src="components/phone/docs/missed-banner.png" width="332" alt="Missed call">

All previews use English demo data. The applications also include Turkish translations. Contacts works offline. Calling, mobile data and SMS require a separate [modem provider](components/phone/docs/modems.md), appropriate kernel support and a configured SIM. The package includes no carrier credentials, Apple firmware, calibration, or personal data.

## Build a combined package

Use a native Linux system with Python 3.11+, Git, CMake, a C++17 compiler, Make, pkg-config, D-Bus, Qt 6 Base, Declarative, SVG, Image Formats and an SQLite Qt driver. The optional D211 call audio helper uses ALSA, libpulse, libsystemd and webrtc-audio-processing-1. The panel tests use the Qt tools under `/usr/lib/qt6/bin` on Arch Linux.

```sh
./suite verify
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach 738287cfd61f494f6e6ecbc3226464853482ac4d
./suite package ../omarchy-a -j 2
```

The package command verifies [the pinned sources](components.lock), runs the tests, and builds a single archive under `out/`. It stages the three applications and the Mobile Data plugin together with the matching QML, default layout and icon templates. The command works on temporary copies of the shell files and leaves the checkout and the live system untouched.

The archive is a **staging overlay for the pinned Omarchy A version**. Merge its `phone-suite/` contents into an image staging tree. Extract it into an empty directory first. Copying these files over a running desktop would conflict with its package manager. Rebuild for a different architecture or desktop revision. A system update can replace custom shell files.

## Integrate with an Omarchy A package build

1. Run `./suite prepare PATH_TO_DISPOSABLE_OMARCHY_A` to check and apply the panel integration in a disposable source checkout. This command edits that checkout.
2. Use `./suite build` and `./suite stage PATH_TO_PACKAGE_ROOT` in the package recipe. Run the distribution build through `orchard build`.
3. Configure the [modem endpoints](components/phone/docs/modems.md) and enable the user agent when a provider is available. Only enable the PCM helper on systems with a compatible baseband audio path. Existing desktop profiles may need the Mobile Data item added in bar settings.

The original projects remain available independently at [Phone](https://github.com/BLTs-Ice/phone), [Contacts](https://github.com/BLTs-Ice/contacts), [Messages](https://github.com/BLTs-Ice/messages) and [Mobile Data](https://github.com/BLTs-Ice/mobile-data). Each snapshot retains its own license. Phone, Contacts and Messages use MIT. The suite tooling and the Mobile Data integration use GPL-2.0-or-later. The shell files come from [Omarchy A](https://github.com/OrchardLinux/omarchy-a/tree/738287cfd61f494f6e6ecbc3226464853482ac4d) with the [shell license](LICENSE.shell) included. Omarchy A itself is distributed under GPL-2.0-or-later.
