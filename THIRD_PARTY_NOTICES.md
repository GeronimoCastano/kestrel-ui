# Third-party notices

Kestrel UI is MIT licensed. The following components keep their own licences.
Their full notices travel with the source that uses them.

## Vendored source

| Component | Where | Licence |
|---|---|---|
| Yoga | `third_party/yoga/` | MIT, see `third_party/yoga/LICENSE` |
| QuickJS | `third_party/quickjs/` | MIT, see `third_party/quickjs/LICENSE` |
| Tree-sitter | `third_party/tree-sitter/` | MIT, see `third_party/tree-sitter/LICENSE`; Unicode tables under ICU |
| tree-sitter-c | `third_party/tree-sitter-c/` | MIT, see `third_party/tree-sitter-c/LICENSE` |
| nanosvg | `third_party/nanosvg/` | zlib, see `third_party/nanosvg/LICENSE.txt` |
| QR Code generator | `third_party/qrcodegen/` | MIT, stated in each file |
| quirc | `third_party/quirc/` | ISC, see `third_party/quirc/LICENSE` |
| Monocypher | `third_party/monocypher/` | BSD-2-Clause or CC0, see `third_party/monocypher/LICENCE.md` |
| AccessKit (header) | `third_party/accesskit/` | MIT or Apache 2.0, with parts under BSD-3-Clause, see the licences beside it |
| Wuffs | `third_party/wuffs/` | MIT or Apache 2.0, stated in the file |
| stb_image_write | `third_party/stb_image_write.h` | Public domain or MIT, stated in the header |
| dr_flac, dr_mp3 | `engine/src/audio/` | Public domain or MIT-0, stated in each header |
| stb_vorbis | `engine/src/audio/stb_vorbis.c` | Public domain, stated in the file |

## Kestrel Chat helper

`apps/chat/bridge/` builds a separate program from Rust crates. Its main
dependency is whatsapp-rust (MIT). The other crates are under MIT, Apache 2.0,
BSD, ISC, Zlib, Unicode 3.0, MIT-0 and CDLA Permissive 2.0 terms.
`apps/chat/bridge/Cargo.lock` lists each one, and
`tools/package/helper_notices.py` writes their licence texts into the app bundle.

## Fonts and icons

Inter, JetBrains Mono, Lexend Deca, Noto and Noto Sans CJK are SIL OFL 1.1.
The texts, hashes and sources are in `assets/licenses/`. Lucide icons are ISC;
see `assets/icons/LICENSE.txt`.

## Platform libraries

SDL3 is zlib licensed. FreeType is under the FreeType Licence or GPLv2.
HarfBuzz is MIT. libunibreak is zlib. FriBidi is LGPL 2.1 or later. SQLite is
public domain. These libraries are linked, not copied into this repository.
The Android SDL Java glue under `platform/android/app/src/main/java/org/libsdl/`
is zlib licensed. The Gradle wrapper is Apache 2.0.

On Windows and Linux an app carries the AccessKit library beside it, which joins it to
screen readers. `tools/package/accesskit.py` downloads the release and checks its hash,
and the packagers copy its licence into the app.

On Windows an app that shows web pages carries Microsoft's WebView2 loader (BSD-3-Clause), which finds the
web view of the system. `tools/package/webview2.py` downloads it and checks its hash, and the packager copies
its licence into the app. On Linux such an app opens the WebKitGTK of the computer (LGPL 2.1 or later) and
carries no copy of it.

An Android app that sells things includes Google's Play Billing library, under the Android Software
Development Kit License Agreement. Gradle downloads it. Other apps carry no part of it.

An Android app that uses `kui.push` includes Google's Firebase Cloud Messaging library, under the Apache
License 2.0. Gradle downloads it. Other apps carry no part of it.

When an app bundle includes a library that is dynamically linked, keep that
library replaceable. Ship the licence texts for every bundled library.

## Services

Kestrel Music uses the Spotify Web API and can run Spotify's Soloist player if
you install it. Music can request lyrics from LRCLIB. Kestrel Chat connects
to WhatsApp. This repository contains no
code or artwork from Spotify, WhatsApp or Meta, and those companies do not
endorse these apps.

## Assets

The interface art, fixtures, icons and screenshots in `assets/` and
`docs/site/assets/` are made for this project unless a file says otherwise.
