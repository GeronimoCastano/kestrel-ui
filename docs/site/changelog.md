# Changelog

The full changelog is maintained in [CHANGELOG.md](https://github.com/GeronimoCastano/kestrel-ui/blob/main/CHANGELOG.md).

## 1.6.0 - 2026-12-28

This release targets Kestrel 0.12.0.

- `kui.controls` has [text fields, lists, menus, date pickers, tables and trees](guides/controls.md) that
  open, close and move by themselves, with the pointer, a finger or the keyboard.
- `kestrel test` runs [tests of an app](guides/testing.md) without a window. A test can click, type and
  read the state.
- Phones: lists follow a finger, fields have a menu with Copy and Paste, and
  [`ui.onBack`](guides/navigation.md) follows a swipe.
- One layout works from [right to left](guides/languages.md), and Kestrel UI's own words come in thirteen languages.
- Apps show [maps](guides/maps.md), [web pages](guides/web-pages.md),
  [video, sound and the camera](guides/audio-and-media.md).
- Apps [sell through the App Store and Google Play](guides/payments.md),
  [sign people in](guides/sign-in.md) and [send notifications](guides/notifications.md).
- `ui.load` asks a server, `image` takes a web address, and [`Outbox`](guides/offline.md) keeps changes until
  the network is back.
- An app opens [more windows](guides/windows.md), [prints and writes PDF files](guides/printing.md), and offers its
  functions to [AI agents](guides/agents.md).
- Screen readers work on Windows and Linux too. The guide [Accessibility](guides/accessibility.md) tells more.
- `tools/package/app.sh` makes the files that the [app stores](guides/stores.md) take.
- **Upgrade:** `tick` names its second parameter `deltaMs`. A long press in `kui.events` is a `ContextMenu`,
  and a dragging finger sends a `PointerMove` as well as a `Pan`. PSD, TGA, HDR and PIC pictures no longer open on
  Windows, Linux and Android. Android apps need SDK Platform 36 to build.

## 1.5.0 - 2026-12-23

This release targets Kestrel 0.11.0.

- `kui.db` holds the whole [SQLite interface](guides/persistence.md).
- **Breaking:** these duplicates are gone:

  | Removed | Write |
  |---|---|
  | `kui.callbacks` | `ui.on(handler)` |
  | `kui.widgetslight` | `kui.widgets` with `theme = widgets.W_LIGHT` |
  | `kui.render.emit` | `kui.session.emitRaw` |
  | `kui.ui.replaceAll` | `text.replace(old, new)` |
  | the database functions of `kui.session` | the functions of `kui.db` |

## 1.4.0 - 2026-12-23

This release targets Kestrel 0.10.0.

- Apps can [update themselves](guides/updates.md) and [send crash reports](guides/crash-reports.md)
  on macOS, Windows and Linux.
- `make dev` [rebuilds an app on each save](guides/hot-reload.md) and keeps its state.
- `kui.chart` draws [bar, line and area charts](guides/charts.md).
- `runMessages` sends [values of your own enum](guides/app-structure.md) to one `update` function.
- Apps [open their own links and files](guides/documents.md), show the system's file
  dialogs and ask about unsaved work.
- `kui.secrets` keeps tokens in the system's store, and `migrateDatabase` runs
  [numbered schema steps](guides/persistence.md).
- `ui.list` and `visibleRows` show [long lists](guides/lists-and-scrolling.md) by building
  only the rows on screen.
- The controls in `kui.widgets` take a [theme](guides/styling.md#one-theme-for-the-app).
- Preferences, instrument notes and keyboard layouts work on Windows and Linux.
- A frame holds 8,192 elements, a text can have any length, and views take less time
  to build and draw.
- **Breaking:** code that reads rare `Node` settings reads them from the part that
  holds them, such as `node.painting`. Views that only build elements need no change.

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
