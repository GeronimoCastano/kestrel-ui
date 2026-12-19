# FAQ

## Is Kestrel UI production ready?

v1.0 is the first public release. macOS is the reference platform; Linux,
Windows, iOS and Android have their own build and verification tables. Read the
limits in the [platform guide](guides/platform-shipping.md) before shipping.

## How is this different from Flutter, Tauri or Electron?

The app is written in Kestrel and compiled to native code. The UI renders without a browser.
The engine includes QuickJS for scripting. Tauri and Electron render a web
page. Flutter draws its own widgets with a Dart runtime. Kestrel UI owns its
layout, text and accessibility tree and uses platform controls where it has them.

## Why is Kestrel a separate language?

The framework's state and message model is designed with the language's
effect, ownership and contract rules. You can read the
[Kestrel documentation](https://geronimocastano.github.io/kestrel/).

## What about the benchmark?

It is one screen on one machine. See [Benchmarks](benchmarks.md) for conditions
and the raw result file. We do not quote numbers without those conditions.

## Can my app use its own fonts and images?

Yes. Put assets in the app folder and load them through the asset list. The
packager ships only what the app references. Check the files' licences and
never ship personal data.

## Is it accessible?

The engine exposes role, label, value, selected, disabled and frame to the
platform accessibility tree. Real screen-reader passes are part of the QA
checklist. See [Accessibility](guides/accessibility.md).

## License

MIT. Third-party code and fonts keep their own licences; see
[THIRD_PARTY_NOTICES.md](https://github.com/GeronimoCastano/kestrel-ui/blob/main/THIRD_PARTY_NOTICES.md).
