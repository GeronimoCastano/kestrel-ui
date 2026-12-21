# Changelog

The full changelog is maintained in [CHANGELOG.md](https://github.com/GeronimoCastano/kestrel-ui/blob/main/CHANGELOG.md).

## Unreleased

- Saved preferences work on Windows and Linux. `kui.preferences` keeps them in a
  small SQLite file in the user's data folder; macOS still uses its defaults
  system. Set `KUI_PREFERENCES_DB` to use another file.
- `kui.audio` instrument notes play on every platform. Windows uses the system
  synthesizer. Linux, iOS and Android use a built-in synthesizer with 16 voices,
  which is also the fallback on Windows.
- `kui.keyboard` labels and characters follow the active system layout on Windows
  and Linux, and `keyboard.changed` reports a layout switch there. Choosing a
  layout that is not active stays a macOS feature.
- `keyboard.shortcutLabel("V")` writes a shortcut the way the platform shows it:
  `⌘V` on Apple systems and `Ctrl+V` elsewhere.
- `tools/package/app.sh macos` builds a universal app for macOS 13 and later with
  a disk image. The Linux target adds a `.deb` and an optional AppImage, and the
  Windows target adds an installer when `makensis` is available. All three take a
  title, version, icon and license folder.
- A frame that matches the one on screen is no longer drawn or presented. A still
  macOS window then keeps one frame buffer: on an M2 Max the Chat demo settles at
  51 MB instead of 79 MB, and Music at 42 MB instead of 61 MB. iOS still draws
  every frame. `KUI_REDRAW=1` turns this off to compare.
- The macOS accessibility tree updates the elements that changed and leaves the
  others alone.
- The platform builds share one source list in `engine/sources.cmake`.
  `tests/tools/test_portability.py` checks that each function Kestrel code can
  call links on each platform.
- Text that wraps is shaped once per paragraph instead of once per line and
  width. A window with 40 changing paragraphs builds and draws in 4.4 ms of CPU
  time on an M2 Max, down from 24 ms, with the same pixels.
- An app that keeps showing new text no longer slows down. The cache of shaped
  text filled up after 1,024 strings and every later string searched all of it.
- `hoverScope`, `focusScope` and `activeScope` find their element through an
  index. A view with 900 scoped elements draws in half the time.
- A frame holds 8,192 elements, up from 2,048. A view with more returns an error
  that says so and names the element it stopped at.
- `kui.list.visibleRows` tells a view which rows of a long list are on screen, so
  a row can hold anything. `virtualRows` and `virtualList` draw rows as tall as
  `rowHeight`; they were always 40 points tall.
- Builders use every parameter they accept. `text` ignored 50, among them
  `hoverOpacity`, `hoverWidth` and `hoverShadowColor`. `column`, `button` and
  `svg` ignored `focusScope` and the focus transforms, `input` ignored
  `maxWidth`, and `row` ignored `boxSizing`.
- Two keys that share their first 63 bytes stay two keys.
- A screen reader reads a text of more than 159 bytes to its end. The engine
  reports text, labels, tooltips and image paths that it has to cut.
- Headless runs work on a machine without a display. An unknown event in a
  `KUI_SCRIPT` file and a `KUI_FRAMES` value that is not a number are reported.

## 1.3.0 - 2026-12-21

This release targets Kestrel 0.9.0.

- Package one Kestrel project with `tools/package/app.sh` for Windows x64,
  Linux, iPhone, iPad or Android arm64. The scripts include declared resources.
  Android builds are debug APKs. Device IPAs require signing and provisioning.
- The renderer allocates blur textures only at the resolutions used by each
  frame. It retires unused filter surfaces and shrinks oversized geometry
  buffers after a burst. Large views can give back node storage when closed.
- The image cache respects its byte budget even for a single large texture,
  keeps visible images and retries eviction after the view changes. The
  software renderer now supports image lookup tables.
- Optional display and monospace fonts load on first use. Kestrel tests and
  executable documentation examples run as part of `make verify`.

## 1.2.0 - 2026-12-21

Response headers for HTTP requests, keyboard characters for selected layouts,
the window in a startup hook, installed runtime assets and the display font,
custom surface text input, and a Kestrel-native macOS app packager. It targets
Kestrel 0.8.0.

## 1.1.0 - 2026-12-20

Routed keyed events, physical keys, MIDI playback, preferences, dialogs,
clipboard, background jobs and memoized components. Controls have a new look,
scrolling eases, and apps open their settings with Command-comma. It targets
Kestrel 0.8.0.

## 1.0.0 - 2026-12-19

First public release. The app model, C engine, five platform targets, native
controls, documentation site and Live Preview are documented here.

[Chat](samples/chat.md) animates outgoing messages and jumps to quoted
messages. [Music](samples/kmusic.md) opens and closes the lyrics view
with a transition. Both apps support system, light and dark appearance
and include offline demos. See each guide for account setup and limits.
