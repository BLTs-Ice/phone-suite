# Phone Suite

[Download all five components](https://github.com/BLTs-Ice/phone-suite/releases/latest) or [get the source ZIP](https://github.com/BLTs-Ice/phone-suite/archive/refs/heads/main.zip). Each download of the source contains the apps, the panel, the language files, the device profiles and the tests. No submodule checkout is needed.

## Recommended

Use [Phone](https://github.com/BLTs-Ice/phone) and its agent for calls and SMS, [Contacts](https://github.com/BLTs-Ice/contacts) for the shared address book, [Messages](https://github.com/BLTs-Ice/messages) for conversations, [Camera](https://github.com/BLTs-Ice/camera) for photos and video and [Mobile Data](https://github.com/BLTs-Ice/mobile-data) for network controls. All five come in this bundle. Contacts works offline.

Camera needs a V4L2 camera driver that delivers NV12 frames. It was built for the iPhone 8 Plus, where it also records through the phone's video encoder.

For an Intel XMM7480 on an A11 iPhone, see [Cellular](https://github.com/BLTs-Ice/cellular) for the experimental driver and modem service. Calls, mobile data and SMS require a separate [modem provider](components/phone/docs/modems.md), a compatible kernel and a configured SIM. This bundle contains no carrier credentials, Apple firmware, calibration or personal data.

When upgrading to `cellular-intel`, install Phone and Mobile Data together from this source revision. Earlier bundles used a board-specific socket and SMS directory. See the [profile migration notes](components/phone/docs/modems.md#intel-package-upgrades) before restarting the Phone agent.

## Preview

| [Phone](components/phone) | [Contacts](components/contacts) | [Messages](components/messages) | [Camera](components/camera) |
|:---:|:---:|:---:|:---:|
| <img src="components/phone/docs/call-controls.png" width="200" alt="Call controls"> | <img src="components/contacts/docs/card.png" width="200" alt="Contact details"> | <img src="components/messages/docs/screenshot.png" width="200" alt="SMS conversation"> | <img src="components/camera/docs/screenshot.png" width="200" alt="Camera controls over a drawn night scene"> |

### [Mobile Data](components/mobile-data)

<img src="components/mobile-data/docs/mobile-4g.png" width="324" alt="Mobile Data with VoLTE and Wi-Fi Calling"> <img src="components/mobile-data/docs/mobile-3g.png" width="324" alt="Data controls for a modem reporting only 2G and 3G">

The top bar and Control Center adapt to the device profile and the provider's reported capabilities. The two examples use simulated radio support. They do not imply support for an untested iPhone.

### Notifications

<img src="components/messages/docs/sms-banner.png" width="332" alt="Incoming text message"> <img src="components/phone/docs/missed-banner.png" width="332" alt="Missed call">

All previews use English demo data. The Camera preview shows a drawing in place of a camera's picture.

## Languages

All five components follow Omarchy’s language setting and fall back to English. They include English, French, German, Italian, Portuguese, Russian, Spanish (Mexico) and Turkish. Browse the catalogs for [Phone](components/phone/src/i18n), [Contacts](components/contacts/src/i18n), [Messages](components/messages/src/i18n), [Camera](components/camera/src/i18n) and [Mobile Data](components/mobile-data/cellular/i18n).

## Build a combined package

Use a native Linux system with Python 3.11+, Git, CMake, a C++17 compiler, Make, pkg-config, D-Bus, Qt 6 Base, Declarative, SVG, Image Formats and an SQLite Qt driver. Camera uses the FFmpeg libraries and PipeWire. The optional D211 call audio helper uses ALSA, libpulse, libsystemd and webrtc-audio-processing-1. The panel tests use the Qt tools under `/usr/lib/qt6/bin` on Arch Linux.

```sh
./suite verify
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach 7005cc0dbaa29b7cbd33eceaf27531101fac860f
./suite package ../omarchy-a -j 2
```

The package command verifies [the pinned sources](components.lock), runs the tests, and builds a single archive under `out/`. It stages the four applications and the Mobile Data plugin together with the matching QML, default layout and icon templates. The command works on temporary copies of the shell files and leaves the checkout and the live system untouched.

The archive is a **staging overlay for the pinned Omarchy A version**. Merge its `phone-suite/` contents into an image staging tree. Extract it into an empty directory first. Copying these files over a running desktop would conflict with its package manager. Rebuild for a different architecture or desktop revision. A system update can replace custom shell files.

## Integrate with an Omarchy A package build

1. Run `./suite prepare PATH_TO_DISPOSABLE_OMARCHY_A` to check and apply the panel integration in a disposable source checkout. This command edits that checkout.
2. Use `./suite build` and `./suite stage PATH_TO_PACKAGE_ROOT` in the package recipe. Run the distribution build through `orchard build`.
3. Configure the [modem endpoints](components/phone/docs/modems.md) and enable the user agent when a provider is available. Only enable the PCM helper on systems with a compatible baseband audio path. Existing desktop profiles may need the Mobile Data item added in bar settings.

## Licenses

Each snapshot retains its own license. Phone, Contacts, Messages and Camera use MIT. The suite tooling and the Mobile Data integration use GPL-2.0-or-later. The shell files come from [Omarchy A](https://github.com/OrchardLinux/omarchy-a/tree/7005cc0dbaa29b7cbd33eceaf27531101fac860f) with the [shell license](LICENSE.shell) included. Omarchy A itself is distributed under GPL-2.0-or-later.
