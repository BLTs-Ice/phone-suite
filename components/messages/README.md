# Messages

A Qt 6 SMS client for Linux phones. Browse conversations, search by contact name, send and retry messages and check delivery reports. The composer estimates the number of SMS parts for GSM and Unicode text.

## Install on Omarchy A

Run as your desktop user in a terminal on the ARM64 phone.

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/messages/main/install.sh | bash
```

Open Messages from the launcher or run `messages`. You can read local conversations offline. Sending and receiving SMS needs a running [Phone agent](https://github.com/BLTs-Ice/phone#install-on-omarchy-a) and a configured modem. The installer sends no messages.

If [Phone Suite](https://github.com/BLTs-Ice/phone-suite) is installed, the script leaves the bundle in place. Update the suite to update this component.

The [installer](install.sh) verifies the SHA-256 digest and package identity before asking pacman to install the [ARM64 release](https://github.com/BLTs-Ice/messages/releases/tag/v0.1.0). The [build recipe](packaging/PKGBUILD) is available separately. To remove this standalone package, run `sudo pacman -R messages`.

## Recommended

[Phone Suite](https://github.com/BLTs-Ice/phone-suite) bundles Phone, Contacts, Messages and the Mobile Data panel. Contacts lets you save unknown numbers from a conversation.

Sending and receiving SMS requires the Phone agent and a separate modem provider such as [Cellular](https://github.com/BLTs-Ice/cellular) for the Intel XMM7480. You can still read saved messages offline.

The current source follows the agent's SMS capability on any board. A service can support texting without calls. When it reports `capabilities.sms: false`, Messages disables sending and retrying while keeping your conversations available.

## Preview

<img src="docs/inbox.png" alt="Conversations with unread counts and delivery status" width="265"> <img src="docs/screenshot.png" alt="SMS conversation with Alice Bennett and a delivery indicator" width="265">

The examples use the [demo address book](https://github.com/BLTs-Ice/contacts/blob/main/tools/demo.vcf) and [fictional conversations](tools/demo-store).

### SMS notification

<img src="docs/sms-banner.png" alt="An SMS from Ben Carter in the Omarchy A banner" width="400">

The Omarchy A banner is rendered with a simulated incoming message.

## How it connects

Phone runs the user agent that owns `org.omarchy.Phone`. It manages the modem connection, SMS submission, delivery reports and the database. Messages reads `~/.local/share/phone/phone.sqlite` in read-only mode and requests changes through D-Bus.

The [provider guide](https://github.com/BLTs-Ice/phone/blob/main/docs/modems.md) explains how to attach a different modem service. No board paths or SIM credentials are required in Messages. The hardware integration was tested on a Linux iPhone 8 Plus (D211). Other models need a compatible provider.

Names come from the shared [Contacts](https://github.com/BLTs-Ice/contacts) vCard directory. Add an unknown number from the conversation view. The single window accepts `sms:` and `smsto:` links and exposes `Show` and `Open(number)` on `org.omarchy.MessagesApp`. Portrait mode uses one page at a time. In landscape, the list and conversation share the screen.

### SIM changes

The current Phone agent reports a missing or locked SIM to Messages. Tap the PIN or PUK banner to open SIM security in Phone's settings. You can still read conversations and compose a draft while locked. Once the SIM is ready, review the destination before sending. The agent marks unsent queued messages as failed on a reported SIM removal or provider disconnect. Sending them again requires an explicit retry.

## Build and install

Use a C++17 compiler, CMake 3.21 or newer, Qt 6 with Quick Controls, QML, Network, D-Bus, SVG, image formats, SQLite and Qt Test. The [test workflow](.github/workflows/test.yml) lists the Arch Linux packages.

The tests use a private session bus provided by `dbus-run-session`. Run `bash tests/check-install` after building to check both the system and relocated launchers in a temporary directory. For a software-rendered session add `-DMESSAGES_DBUS_SOFTWARE=ON` to the build command.

```sh
bin/build -DCMAKE_INSTALL_PREFIX="$HOME/.local"
CMAKE_BUILD_PARALLEL_LEVEL=2 bin/test
cmake --install build
```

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
  MESSAGES_STORE="$dir/demo.sqlite" dbus-run-session -- ./build/messages
)
```

## Language and appearance

Messages includes eight languages. Choose [English](src/i18n/en.json), [French](src/i18n/fr.json), [German](src/i18n/de.json), [Italian](src/i18n/it.json), [Portuguese](src/i18n/pt.json), [Russian](src/i18n/ru.json), [Spanish (Mexico)](src/i18n/es-MX.json) or [Turkish](src/i18n/tr.json) in Omarchy, or for Phone, Messages and Contacts together in Phone under **Settings → Language**. Without a choice there the app follows `~/.config/omarchy/language`. It falls back to English.

To add a language, place the translated JSON in [src/i18n](src/i18n) and register it in [resources.qrc](src/resources.qrc). Preserve placeholders and plural categories. Run the catalog tests before submitting a change.

All three apps honor `PHONE_COUNTRY_CODE`. A Turkish system locale or the value `90` enables Turkish national number formatting. In other regions national numbers pass through as dialled. An explicit international prefix is preserved. Use the same setting for the agent and all three apps.

Omarchy A packages can set `-DOMARCHY_ICON_SETS=ON` when configuring CMake with the system prefix. This installs theme templates in the Papercraft and Arcade sets. The Original set uses the standard hicolor SVG. For an existing per-user installation, use the [theme icon helper](https://github.com/BLTs-Ice/phone/blob/main/tools/theme-icons) from Phone.

The [icon template](share/messages.svg.tpl) follows the Omarchy palette. A package can place it at `$OMARCHY_PATH/icons/papercraft/messages.svg.tpl` and in the corresponding Arcade directory. Per-user overrides live in `~/.config/omarchy/icons/<set>/`. Omarchy leaves an existing user SVG in place. Keep a backup of the stock [SVG](share/messages.svg) when converting a local installation. Reinstalling Messages preserves an existing theme link.

## Shortcuts

| Key | Action |
| --- | --- |
| `N`, `Ctrl+N` | Write a new message |
| `/` | Search the conversations |
| `↑` `↓` | Pick a conversation |
| `Enter` | Open it, or send what is written |
| `Shift+Enter` | Start a new line |
| `Esc` | Leave the field, or go back |
| `?`, `F1` | Show or hide the shortcuts |
| `Q`, `Ctrl+Q` | Quit |

## License

[MIT](LICENSE).
