# Changelog

The full changelog is maintained in [CHANGELOG.md](https://github.com/GeronimoCastano/kestrel-ui/blob/main/CHANGELOG.md).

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
