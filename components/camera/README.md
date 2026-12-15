# Camera

A camera for Omarchy on a phone held upright: photos and video from the rear,
telephoto and front cameras, with sound, through the phone's own video encoder
where it has one. Built for the iPhone 8 Plus running Omarchy A.

Photos go to `~/Pictures/Camera`, videos to `~/Videos/Camera`. Camera works independently and is also included in [Phone Suite](https://github.com/BLTs-Ice/phone-suite).

<img src="docs/screenshot.png" width="230" alt="The camera window over a drawn night scene of blue mountains: lens chips, photo and video modes, the shutter and the zoom slider">

The preview shows a drawing, [docs/viewfinder.svg](docs/viewfinder.svg), in place of a camera's picture, with stand-in lenses.

## Using it

The whole window is the viewfinder; what the picture leaves free is filled
with a dim, blurred copy of it. Tap to focus there, hold to lock focus and
exposure. The chips above the controls pick the lens, the video quality and
focusing by hand.

Held on its side, the device saves photos and videos the way it is held,
from every camera and at every size; a video keeps the way it was held when
it began. The controls stay where they are on the device, under the same
thumb, and what is drawn on them turns to face whoever holds it. How the
device is held comes from its accelerometer, through iio-sensor-proxy.

Two fingers zoom a photo, up to five times, by cropping to its middle; the
chip of the lens in use says how far, and a tap on it goes back. A video's
frames go to the encoder as the camera gives them, so a video zooms as far as
the camera zooms them itself, also while it records: on the iPhone 8 Plus a
little over twice at 1080p, and hardly at 4K.

Where the camera gives its photos while it streams, as the iPhone 8 Plus
does with its own driver, a photo is taken without stopping the viewfinder,
and the next can follow while it is written.

On a device held in the hand the picture is laid out over the whole screen,
so a video keeps the screen's width and its top lies under the desktop's bar.

| Key | Action |
| --- | --- |
| Space | Take a photo, or start and stop a video |
| V | Switch between photo and video |
| C | Next camera |
| F | Focus again |
| L | Lock focus and exposure |
| ↑ ↓ | Brighter or darker |
| + − | Zoom in or out |
| O | Open the last photo or video |
| ? | Show or hide the shortcuts |
| Q | Quit, or end the video being recorded |

`camera --help` and `camera --version` answer without a display. There is
nothing else to drive from the command line: the app needs its cameras.

## Language

Camera includes eight languages. Choose [English](src/i18n/en.json), [French](src/i18n/fr.json), [German](src/i18n/de.json), [Italian](src/i18n/it.json), [Portuguese](src/i18n/pt.json), [Russian](src/i18n/ru.json), [Spanish (Mexico)](src/i18n/es-MX.json) or [Turkish](src/i18n/tr.json) in Omarchy. The app follows `~/.config/omarchy/language` and falls back to English.

To add a language, place the translated JSON in [src/i18n](src/i18n) and register it in [resources.qrc](src/resources.qrc). Preserve placeholders. Run the catalog tests before submitting a change.

## Building

The menu lists this app as **Camera (Phone Suite)** so you can distinguish it from
Omarchy A's built-in `omacam`. You can install it on its own and run `camera`.

```sh
bin/build   # cmake into build/
bin/test    # builds, then runs the tests offscreen
bash tests/check-install
cmake --install build --prefix ~/.local
```

It needs Qt 6 (base, declarative, svg, wayland), FFmpeg's libraries and
PipeWire. The tests use a private session bus through `dbus-run-session`.
The installer preserves existing theme icon links. When installed outside
`/usr`, the launcher entry names the binary
by its full path, because a launcher's path has no `~/.local/bin`.
`-DOMARCHY_ICON_SETS=ON` also installs the icon template for Omarchy A's
icon sets.

## The icon

`share/camera.svg` is the icon in fixed colors, for desktops that draw it as
it is. `share/camera.svg.tpl` is the same drawing for Omarchy's icon sets,
which color it with the theme: put it in `~/.config/omarchy/icons/papercraft/`
and run `omarchy-theme-set-icons`.

## Where it leaves Omarchy's app conventions, and why

- **It links FFmpeg's libraries** instead of running the `ffmpeg` command.
  Picture and sound stay together only when every frame carries the time the
  camera took it and every block of sound the time the microphone heard it,
  and the first block of AAC is placed by hand; the command line gives no say
  over either. With the libraries the two are about 12 ms apart, and the same
  from one recording to the next.
- **What lies on the picture is white on a dark veil**, whatever the theme: a
  theme's colors can't be read on whatever the camera happens to see. The
  accent, the corners and everything off the picture follow the theme.
- **Q does not ask before quitting.** There is no unsaved work to lose: a
  photo is on disk when it is taken, and a video being recorded is ended and
  saved first, with Q then only ending the video.
