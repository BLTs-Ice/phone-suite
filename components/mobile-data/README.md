# Mobile Data

Signal bars in the Omarchy A top bar and on the lock screen, plus a Mobile Data tile and a Control Center page. Tap the bar indicator or long-press the tile to open the page. The tile switches data on and off. The page uses the Wi-Fi panel's button style for radio limits and can show separate VoLTE and Wi-Fi Calling switches.

The Signal section shows the serving network. A provider can supply `network_name` directly. On supported Intel phones, the open page reads `network` from the board's private socket when `network_revision` changes. It discards stale replies and falls back to the radio technology if the network name is unavailable. A SIM's home provider may differ from the serving network while roaming.

The page adds “WiFi” while Wi-Fi Calling is registered or carries the current call. Choosing Wi-Fi Calling or connecting to Wi-Fi alone leaves the name unchanged. The top bar and lock screen never request a network name.

## Install on Omarchy A

Run as your desktop user in a terminal on the ARM64 phone. **Setup turns on mobile data, VoLTE and Wi-Fi Calling where supported. Your carrier may charge for data, including roaming.**

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/mobile-data/main/install.sh | bash
```

To keep the modem and its preferences unchanged, use this command instead.

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/mobile-data/main/install.sh | bash -s -- --apps-only
```

The installer adds the signal indicator to the bar. On compatible Omarchy A desktops it also provides a Control Center tile and a lock screen indicator. Tap the tile to switch data on or off, or hold it for SIM and network settings. A desktop update that changes the tested components keeps the bar popup and restores the original desktop controls.

A configured provider, a compatible kernel and a ready SIM are required for service. No device firmware or credentials are included. The installer never enters a PIN or PUK. After unlocking a SIM, run `mobile-data-setup` to retry. Enabled preferences and carrier registration are reported separately.

If [Phone Suite](https://github.com/BLTs-Ice/phone-suite) is installed, the script leaves the bundle in place. Update the suite to update this component.

The [installer](install.sh) verifies the SHA-256 digest and package identity before asking pacman to install the [ARM64 release](https://github.com/BLTs-Ice/mobile-data/releases/tag/v1.0.0). The [build recipe](packaging/PKGBUILD) is available separately. To remove this standalone package, run `sudo pacman -R mobile-data`. Removing the panel leaves the modem service and network preferences in place.

## Recommended

[Phone Suite](https://github.com/BLTs-Ice/phone-suite) bundles Phone, Contacts, Messages and the Mobile Data panel.

The panel works independently of those apps. It needs a separate modem provider such as [Cellular](https://github.com/BLTs-Ice/cellular) for the Intel XMM7360 and XMM7480. The panel includes no firmware, SIM data or carrier credentials.

## Preview

<img src="docs/mobile-4g.png" alt="4G data with VoLTE and Wi-Fi Calling enabled" width="342"> <img src="docs/mobile-3g.png" alt="A modem offering only 2G and 3G" width="342">

The Mobile Data page uses Omarchy A’s Style and Border components with the square-corner theme from the iPhone 8 Plus. The two radio profiles are simulated. The left provider reports LTE and both calling features. The right provider reports only 2G and 3G. Neither example reads a SIM or displays a real carrier.

## Languages

Mobile Data follows the Omarchy language setting and falls back to English. The panel includes [English](cellular/i18n/en.json), [French](cellular/i18n/fr.json), [German](cellular/i18n/de.json), [Italian](cellular/i18n/it.json), [Portuguese](cellular/i18n/pt.json), [Russian](cellular/i18n/ru.json), [Spanish (Mexico)](cellular/i18n/es-MX.json) and [Turkish](cellular/i18n/tr.json).

## Build with Omarchy A

Use a clean, disposable [Omarchy A](https://github.com/OrchardLinux/omarchy-a) checkout. The integration script validates the expected QML anchors and the default bar layout, then installs the bundled plugin and generates its device map. It never edits a running shell or a user's home directory.

```sh
git clone https://github.com/OrchardLinux/omarchy-a.git ../omarchy-a
git -C ../omarchy-a checkout --detach ac4d5bb8f896f656b20adf717e618c85e07993db
python3 shell-patch.py --check ../omarchy-a
python3 shell-patch.py ../omarchy-a
orchard build ../omarchy-a --platform apple-16k
```

Choose the Orchard platform for your device. The default layout places Mobile Data before Wi-Fi. A one-time Omarchy migration adds the widget to an existing layout with a single Wi-Fi widget. It leaves a disabled plugin, a pre-existing placement or a layout without Wi-Fi alone. The controls stay hidden until the provider reports hardware. The panel waits for the provider to acknowledge a data request before accepting another one. Installing it never initiates a connection.

This integration targets Omarchy A Edge `ac4d5bb8f896`. It preserves the Night Light and Focus controls. Use a fresh upstream checkout to build without the panel.

## Device trees and providers

The current source looks for a compatible [external provider](providers/external.json) even on an unlisted board, a device without a device tree or a tablet with no built-in modem. A provider can appear after login. Without a valid hardware report the controls stay hidden. Adding a new model needs no panel change when its service uses the shared interface.

Linux's `/sys/firmware/devicetree/base/compatible` selects any special paths or limits from the [board descriptions](devices). Several boards can share a [provider](providers). A `none` entry describes the absence of a built-in modem and still allows an external provider.

* The Intel [iPhone 7](devices/d101/modem.json) and [7 Plus](devices/d111/modem.json) use the [XMM7360 profile](providers/xmm7360.json). It uses the Cellular control socket for SIM security and follows the network and calling capabilities reported by the service.
* [D211](devices/d211/modem.json), D201 and D221 share an [XMM7480 profile](providers/xmm7480.json). The panel reads `/run/cellular/status.json` and calls `/usr/bin/cellular`. It can read the original D211 status path and older `ims_supported` flag until the new `cellular.service` is installed. The iPhone 8 Plus is the hardware development target. D201 and D221 still need testing on hardware.
* The [iPhone 6](devices/n61/modem.json) and [iPhone 6s](devices/n71/modem.json) use the external provider contract. Their controls depend on the driver's actual capabilities. A profile does not supply a working driver.
* Set `limits` in a board description to restrict a shared provider. A board without LTE can use `"limits": {"networks": ["2g", "3g"], "volte": false}`. A null limit delegates the decision to the provider.

Run `python3 devices.py --import PATH_TO_ORCHARD` to add missing board directories from the [Orchard device catalog](https://github.com/OrchardLinux/orchard/tree/main/devices). Existing profiles are kept. Rerun the integration script after changing profiles. Add a provider file to select other absolute status and command paths. Those paths come from the build and cannot be changed by a status update.

### Provider contract

Publish a small, atomically replaced UTF-8 JSON file. The [external profile](providers/external.json) reads `/run/cellular/status.json` and invokes `/usr/bin/cellular` with a fixed argument list. A data-only example follows.

```json
{
  "hardware": true, "modem": true, "registered": true,
  "data": true, "data_wanted": true, "rat": "3G", "max": "3g",
  "bars": 3, "signal": 74, "call": "idle",
  "capabilities": {
    "calls": false, "sms": false, "data": true,
    "networks": ["2g", "3g"],
    "volte": false,
    "wifi_calling": false
  }
}
```

* Report `hardware` and `modem` as booleans and `capabilities` as an object. Only the legacy Intel profile can omit the capability object. Expose the same status through `cellular status` for setup.
* Set `capabilities.data` to `false` to keep the signal indicator without a data switch. Older services can report `data_wanted` or `data` without the flag. Setup changes the data preference only if `data_wanted` is a boolean.
* Phone and Messages use `capabilities.calls` and `capabilities.sms` for outgoing calls and messages. Also supply them in the [Phone status event](https://github.com/BLTs-Ice/phone/blob/main/docs/modems.md). These features work independently of data.
* `capabilities.networks` lists selectable limits. The current connection (`rat`) and the selected limit (`max`) never determine what the radio supports. Each button requires agreement between the board and provider.
* `capabilities.volte` also requires 4G. Wi-Fi Calling can be available on its own. An explicit `ims_supported: false` disables both. `ims_volte` and `ims_wifi` describe saved preferences. `ims` and `ims_call` use `volte`, `wificalling` or an empty string.
* Commands are `data on|off`, `max 2g|3g|4g`, `ims volte on|off` and `ims wifi on|off`. State changes are acknowledged by the next status update. During a call or a provider transition, conflicting controls are unavailable. Providers must enforce their own access and capability checks.
* `modem_state` is optional: `off`, `starting`, `ready`, `silent`, `restarting` or `dead`. In any state but `ready` the panel hides the signal and the connection. It shows a modem that does not answer in the bar as well, and asks for a restart of the phone when the state is `dead`.
* When a provider advertises `capabilities.sim_pin`, the panel reflects `sim_lock` in the bar tooltip and mobile data page. A missing or locked SIM clears stale signal and network labels. Existing data and calling preferences can be turned off while locked.

### SIM security

With Phone installed, SIM security is in **Phone → Settings → SIM security**. The panel shows a button to it while the card is locked and `capabilities.sim_pin` is true. External providers use Phone for PIN entry. The panel never accepts a socket or command path from a status file. The rest of this section applies to profiles with a built-in SIM socket when Phone is absent.

Open **Mobile Data → SIM security**. A locked card offers PIN entry or PUK recovery. A ready card offers the applicable enable, disable and change actions. The provider must report the lock state, remaining attempts and a single-use token. PINs are 4–8 digits. Unblocking requires the operator's eight-digit PUK and two matching entries of a new PIN. **Never guess a PUK.** Check with the carrier if the remaining attempts are low.

The masked keypad sends a single confirmation over the trusted local Unix socket. It keeps credentials out of command arguments, the clipboard, notifications and D-Bus. Closing the page clears its input. A timeout or lost response never triggers an automatic retry. Check the current SIM state before trying again.

The standalone Phone Suite package loads [Standalone.qml](standalone/Standalone.qml) to show this page directly from the bar. Image builders can integrate it into Control Center and the lock screen with the shell patch.

## Tests

Python 3.11+, Qt 6 Quick Test, qmlformat and an Omarchy A source tree are required for all checks. The Qt tests run offscreen against synthetic state and capture commands in memory.

```sh
python3 -m unittest -v
OMARCHY_SHELL=../omarchy-a/desktop/shell/shell python3 test-panel
```

The [test workflow](.github/workflows/test.yml) pins the Omarchy A revision so changes to its QML APIs can be reviewed deliberately.

## License

GPL-2.0-or-later. See [LICENSE](LICENSE).
