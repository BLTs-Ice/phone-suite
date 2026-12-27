# Contacts

A local vCard address book for Linux phones. Find people by name, company or number. Edit contact details, add photos and import vCards from other devices. Contacts works offline without a modem.

## Install on Omarchy A

Run as your desktop user in a terminal on the ARM64 phone.

```bash
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/contacts/main/install.sh | bash
```

Open Contacts from the launcher or run `contacts`. The address book works offline. SIM import needs a compatible modem provider. Calling and sending messages use the separate Phone and Messages apps.

If [Phone Suite](https://github.com/BLTs-Ice/phone-suite) is installed, the script leaves the bundle in place. Update the suite to update this component.

The [installer](install.sh) verifies the SHA-256 digest and package identity before asking pacman to install the [ARM64 release](https://github.com/BLTs-Ice/contacts/releases/tag/v1.0.0). The [build recipe](packaging/PKGBUILD) is available separately. To remove this standalone package, run `sudo pacman -R contacts`.

## Recommended

[Phone Suite](https://github.com/BLTs-Ice/phone-suite) bundles Phone, Contacts, Messages and the Mobile Data panel. Contacts works on its own as an offline address book.

You can install Contacts alone. Only calls, SMS and mobile data need a separate modem provider such as [Cellular](https://github.com/BLTs-Ice/cellular) for the Intel XMM7480.

## Preview

<img src="docs/screenshot.png" alt="Contacts sorted alphabetically" width="230"> <img src="docs/card.png" alt="Contact details with call and message shortcuts" width="230"> <img src="docs/edit.png" alt="Edit a contact and add a photo" width="230">

The [demo address book](tools/demo.vcf) uses fictional names and numbers. All three views show the same local data.

## Files and photos

Contacts stores one vCard per person under `~/.local/share/contacts/phone/`. It keeps unrecognized properties when editing a card and skips a repeated import of an existing name and numbers. Open a `.vcf` file, use **Import** or run `contacts import FILE...`. Where the desktop has no file chooser, as on Omarchy A, **Import** lists the `.vcf` files in your home folder, Downloads, Documents and on plugged-in disks.

Tap the portrait in the editor to choose a local JPEG, PNG or WebP. Saving embeds a square JPEG up to 320 × 320 in the vCard. The source image stays intact. Removing the portrait restores the initials or default avatar. Existing embedded JPEG, PNG and WebP images are supported. The reader never fetches a remote image.

## Import from SIM

With a running [Cellular](https://github.com/BLTs-Ice/cellular) service that advertises `sim_contacts`, choose **Import → Import from SIM**. Unlock the SIM in Mobile Data first. The preview shows occupied slots, available contacts, phone numbers and readable email addresses. Select the rows to copy and confirm. Phone and Messages will see the saved vCards.

The import reads the card without modifying it. It skips hidden or incomplete primary records, extended numbers and duplicate names with the same numbers. A warning flags partial email data. Removing the card or losing the service discards the preview. The regular vCard importer remains available without a modem.

## App integration

Phone and Messages read the same address book. **Call** and **Message** open the appropriate application over the session bus. If Phone has recorded calls with a contact, the card has a **Recordings** row that opens them in Phone. The [provider guide](https://github.com/BLTs-Ice/phone/blob/main/docs/modems.md) covers porting the telephony service to another model.

The `org.omarchy.ContactsApp` service provides `Show`, `Add(number)`, `Edit(key)` and `Import(path)`. It preserves an unsaved edit if another application requests a different card. Phone can open an editor from its contact details page. The hardware integration was tested on an iPhone 8 Plus running Omarchy A.

## Build and install

Use a C++17 compiler, CMake 3.21 or newer, Qt 6 with Quick Controls, QML, Network, D-Bus, SVG, image formats and Qt Test. The [test workflow](.github/workflows/test.yml) lists the Arch Linux packages.

The tests use a private session bus provided by `dbus-run-session`. Run `bash tests/check-install` after building to check both the system and relocated launchers in a temporary directory.

```sh
bin/build -DCMAKE_INSTALL_PREFIX="$HOME/.local"
CMAKE_BUILD_PARALLEL_LEVEL=2 bin/test
cmake --install build
```

For software-rendered labwc sessions, configure with `-DCONTACTS_DBUS_SOFTWARE=ON` so a D-Bus activation uses the same Qt Quick backend as the home screen.

## Try sample data

Use a temporary home and an isolated session bus for demos. The examples use the +1 country code. No SIM or running modem is required.

```sh
(
  dir="$(mktemp -d)"
  export HOME="$dir" XDG_DATA_HOME="$dir/data" XDG_CONFIG_HOME="$dir/config" XDG_STATE_HOME="$dir/state"
  export PHONE_COUNTRY_CODE=1 CONTACTS_DIR="$dir/people"
  mkdir -p "$CONTACTS_DIR"
  ./build/contacts import tools/demo.vcf
  dbus-run-session -- ./build/contacts
)
```

## Language and appearance

Contacts includes eight languages. Choose [English](src/i18n/en.json), [French](src/i18n/fr.json), [German](src/i18n/de.json), [Italian](src/i18n/it.json), [Portuguese](src/i18n/pt.json), [Russian](src/i18n/ru.json), [Spanish (Mexico)](src/i18n/es-MX.json) or [Turkish](src/i18n/tr.json) in Omarchy, or for Phone, Messages and Contacts together in Phone under **Settings → Language**. Without a choice there the app follows `~/.config/omarchy/language`. It falls back to English.

To add a language, place the translated JSON in [src/i18n](src/i18n) and register it in [resources.qrc](src/resources.qrc). Preserve placeholders and plural categories. Run the catalog tests before submitting a change.

All three apps honor `PHONE_COUNTRY_CODE`. A Turkish system locale or the value `90` enables Turkish national number formatting. In other regions national numbers pass through as dialled. An explicit international prefix is preserved. Use the same setting for the agent and all three apps.

Omarchy A packages can set `-DOMARCHY_ICON_SETS=ON` when configuring CMake with the system prefix. This installs theme templates in the Papercraft and Arcade sets. The Original set uses the standard hicolor SVG. For an existing per-user installation, use the [theme icon helper](https://github.com/BLTs-Ice/phone/blob/main/tools/theme-icons) from Phone.

The [icon template](share/contacts.svg.tpl) follows the Omarchy palette. A package can place it at `$OMARCHY_PATH/icons/papercraft/contacts.svg.tpl` and in the corresponding Arcade directory. Per-user overrides live in `~/.config/omarchy/icons/<set>/`. Omarchy leaves an existing user SVG in place. Keep a backup of the stock [SVG](share/contacts.svg) when converting a local installation. Reinstalling Contacts preserves an existing theme link.

## Shortcuts

| Key | Action |
| --- | --- |
| `N`, `Ctrl+N` | Add a contact |
| `I` | Import a vCard file or contacts from a supported SIM |
| `/` | Search the contacts |
| `↑` `↓` | Pick a contact |
| `Enter` | Open it |
| `C` / `M` | Call or text the open contact |
| `E` | Edit the open contact |
| `Ctrl+S` | Save the contact being edited |
| `Esc` | Leave the field, or go back |
| `?`, `F1` | Show or hide the shortcuts |
| `Q`, `Ctrl+Q` | Quit |

## License

[MIT](LICENSE).
