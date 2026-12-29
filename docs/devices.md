# iPhone and cellular iPad coverage

[Installer](../README.md#install) · [Hardware tests](../README.md#tested-on-hardware) · [Screenshots](gallery/) · [Visual guide](https://github.com/BLTs-Ice/phone-suite/releases/download/v0.2.1/Phone-Suite-0.2.1.pdf)

Phone Suite 0.2.1 targets all 21 iPhone models and 21 cellular iPad models marked `supported` in this [Orchard catalogue](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/compatibility.md). Several models have different boards or modems. Select the board code to check its hardware status.

**What “supported” means here.** Orchard builds the desktop for these boards. The table lists the package architecture and screen layout used to test Phone Suite. An operating system image alone cannot provide calls, SMS or mobile data. The kernel, modem service, SIM, carrier and, for calls, audio routing all matter. On iPad, SMS and data require a compatible provider. A data-only SIM may lack SMS.

- Of 59 board profiles, 57 have an installation path in this catalogue. Both iPhone 5c boards are build targets only. A listed installation path can still be untested on hardware.
- Sizes are logical display dimensions before the desktop reserves space for its bars or the keyboard. Turn the device to swap the dimensions. The apps use the space available to their windows.
- The installer reads the system device tree and `pacman-conf Architecture`. It selects one package and stops before downloading if it cannot identify the family or architecture. The profile tests also cover Wi-Fi iPads and board identities that Orchard knows but does not build for.

## iPhone

`phone-suite` includes Phone, Messages, Contacts, Mobile Data and the call and SMS agent. On the Plus models, Messages and Contacts switch to two panes in landscape.

| Model | Board | System | Portrait | Guide page |
| --- | --- | --- | ---: | ---: |
| iPhone 4s | [N94](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n94.md) | `armv7h` | 320 × 480 | 11 |
| iPhone 5 | [N41](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n41.md), [N42](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n42.md) | `armv7h` | 320 × 568 | 12 |
| iPhone 5c | [N48](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n48.md), [N49](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n49.md) | `armv7h` | 320 × 568 | 13 |
| iPhone 5s | [N51](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n51.md), [N53](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n53.md) | `aarch64` | 320 × 568 | 14 |
| iPhone 6 | [N61](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n61.md) | `aarch64` | 375 × 667 | 15 |
| iPhone 6 Plus | [N56](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n56.md) | `aarch64` | 432 × 768 | 16 |
| iPhone 6s | [N71](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n71.md), [N71M](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n71m.md) | `aarch64` | 375 × 667 | 17 |
| iPhone 6s Plus | [N66](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n66.md), [N66M](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n66m.md) | `aarch64` | 432 × 768 | 18 |
| iPhone SE (2016) | [N69](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n69.md), [N69U](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n69u.md) | `aarch64` | 320 × 568 | 19 |
| iPhone 7 | [D10](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d10.md), [D101](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d101.md) | `aarch64` | 375 × 667 | 20 |
| iPhone 7 Plus | [D11](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d11.md), [D111](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d111.md) | `aarch64` | 432 × 768 | 21 |
| iPhone 8 | [D20](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d20.md), [D201](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d201.md) | `aarch64` | 375 × 667 | 22 |
| iPhone 8 Plus | [D21](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d21.md), [D211](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d211.md) | `aarch64` | 432 × 768 | 23 |
| iPhone X | [D22](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d22.md), [D221](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d221.md) | `aarch64` | 375 × 812 | 24 |
| iPhone XR | [N841](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n841.md) | `aarch64` | 414 × 896 | 25 |
| iPhone XS | [D321](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d321.md) | `aarch64` | 375 × 812 | 26 |
| iPhone XS Max | [D331](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d331.md), [D331P](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d331p.md) | `aarch64` | 414 × 896 | 27 |
| iPhone 11 | [N104](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/n104.md) | `aarch64` | 414 × 896 | 28 |
| iPhone 11 Pro | [D421](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d421.md) | `aarch64` | 375 × 812 | 29 |
| iPhone 11 Pro Max | [D431](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d431.md) | `aarch64` | 414 × 896 | 30 |
| iPhone SE (2020) | [D79](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/d79.md) | `aarch64` | 375 × 667 | 31 |

## Cellular iPad

`phone-suite-tablet` includes Messages, Contacts, Mobile Data and an SMS agent. There is no dialler, call service, voice helper or call recorder. The signal indicator appears when a modem is available.

| Model | Board | System | Portrait | Guide page |
| --- | --- | --- | ---: | ---: |
| iPad mini | [P107](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/p107.md) | `armv7h` | 768 × 1024 | 33 |
| iPad mini 2 | [J86](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j86.md), [J87](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j87.md) | `aarch64` | 768 × 1024 | 34 |
| iPad mini 3 | [J86M](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j86m.md), [J87M](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j87m.md) | `aarch64` | 768 × 1024 | 35 |
| iPad mini 4 | [J97](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j97.md) | `aarch64` | 768 × 1024 | 36 |
| iPad mini 5 | [J211](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j211.md) | `aarch64` | 768 × 1024 | 37 |
| iPad 3 | [J2A](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j2a.md) | `armv7h` | 768 × 1024 | 38 |
| iPad 4 | [P102](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/p102.md), [P103](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/p103.md) | `armv7h` | 768 × 1024 | 39 |
| iPad 5 | [J72S](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j72s.md), [J72T](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j72t.md) | `aarch64` | 768 × 1024 | 40 |
| iPad 6 | [J72B](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j72b.md) | `aarch64` | 768 × 1024 | 41 |
| iPad 7 | [J172](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j172.md) | `aarch64` | 810 × 1080 | 42 |
| iPad 8 | [J172A](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j172a.md) | `aarch64` | 810 × 1080 | 43 |
| iPad 9 | [J182](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j182.md) | `aarch64` | 810 × 1080 | 44 |
| iPad Air | [J72](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j72.md), [J73](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j73.md) | `aarch64` | 768 × 1024 | 45 |
| iPad Air 2 | [J82](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j82.md) | `aarch64` | 768 × 1024 | 46 |
| iPad Air 3 | [J218](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j218.md) | `aarch64` | 834 × 1112 | 47 |
| iPad Pro 9.7″ | [J128](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j128.md) | `aarch64` | 768 × 1024 | 48 |
| iPad Pro 12.9″ (2015) | [J99A](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j99a.md) | `aarch64` | 1024 × 1366 | 49 |
| iPad Pro 10.5″ | [J208](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j208.md) | `aarch64` | 834 × 1112 | 50 |
| iPad Pro 12.9″ (2017) | [J121](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j121.md) | `aarch64` | 1024 × 1366 | 51 |
| iPad Pro 11″ (2020) | [J418](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j418.md) | `aarch64` | 834 × 1194 | 52 |
| iPad Pro 12.9″ (2020) | [J421](https://github.com/OrchardLinux/orchard/blob/79eb948a211f4feb2e408afb9e58b85033396edb/docs/devices/j421.md) | `aarch64` | 1024 × 1366 | 53 |

## What the tests exercise

- Installer selection uses real board identifiers and a simulated device tree. Package checks examine the machine type of each executable and the installed files and dependencies of both editions.
- Qt tests resize open windows, switch between portrait and landscape, and check that selections and message drafts survive rotation. The control and panel tests use a simulated modem. The gallery uses demonstration contacts and conversations.
- The ARM64 desktop tests use a private session bus and a headless Wayland display. The ARMv7 tests use emulation, including a guest Linux kernel to launch the 32-bit programs. Neither test places a call or sends a message over a live network.

See [provider requirements](../README.md#connect-the-modem) for the modem interface and the [changelog](../CHANGELOG.md#hardware-tests) for historical tests on an Intel iPhone 8 Plus. Emergency calling is unsupported.
