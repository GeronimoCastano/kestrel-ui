# Kestrel UI

Build native apps for macOS, Windows, Linux, iOS and Android in
[Kestrel](https://github.com/GeronimoCastano/kestrel).

If you know HTML, CSS and JavaScript, the ideas will feel familiar. Nest
elements to describe a screen, set properties for layout and styling, and
attach handlers to update state. You write all three in one `.kes` file.
The result runs as a native app without bundling a browser.

[Run the counter](#run-the-counter) · [Performance](#performance) · [Live components](https://geronimocastano.github.io/kestrel-ui/examples/components/) · [Documentation](https://geronimocastano.github.io/kestrel-ui/)

[![Watch Kestrel UI in action. A hover animation expands one landscape panel as the others shrink.](docs/site/assets/poster.jpg)](https://geronimocastano.github.io/kestrel-ui/#launch-film)

**[Watch the 67-second film](https://geronimocastano.github.io/kestrel-ui/#launch-film)** · [Download MP4 · 720p60 · 7.97 MB](docs/site/assets/kestrel-ui-720p60.mp4?raw=true)

## Run the counter

With [Kestrel and the UI libraries installed](docs/site/getting-started/install.md),
save this as `counter.kes`. Kestrel UI 1.0.0 targets Kestrel 0.7.0.

```kestrel
import kui.app.{run, Ui, ALIGN, JUSTIFY}
import kui.ui.{Node, column, button}

class Counter {
    public var count : Int
    new() { this.count = 0 }
}

function view(s : Counter, mut ui : Ui[Counter]) : Node or Error {
    let increment := ui.on(t => { t.count += 1 })?
    column(width = ui.safeWidth, height = ui.safeHeight, fillColor = 0x0C0C11FF,
           align = ALIGN.center, justify = JUSTIFY.center, children = [
        button(f"Count {s.count}", increment, key = "add",
               width = 240.0, height = 100.0, fontSize = 46.0,
               fillColor = 0xD0FF5AFF, textColor = 0x0C0C11FF, radius = 50.0),
    ])
}

run("Counter", 320, 180, Counter(), view, barColor = 0x0C0C11FF, textColor = 0xFFFFFFFF)?
```

```sh
kestrel run counter.kes
```

Press the button to increment the count. The class holds the state,
`column` centers the button, and `ui.on` handles a press.

Kestrel also supports pattern matching, checked contracts and
[theorems](https://github.com/GeronimoCastano/kestrel/blob/main/SYNTAX.md).
The compiler checks proofs and erases them from the executable.

[Follow the tutorial](https://geronimocastano.github.io/kestrel-ui/getting-started/first-app/)
or try [Live Preview in VS Code](docs/site/guides/live-preview.md).

## Performance

We built the same [Tempo screen](apps/tempo) with four frameworks.
These charts come from the film. They show the 17 December 2026 measurements
on a MacBook Pro M2 Max with 32 GB of RAM running macOS 27 arm64.
Startup and memory figures are medians of five launches.

![Cold start in milliseconds. Kestrel 155, Flutter 268, Tauri 511, Electron 395.](docs/site/assets/benchmarks/startup.png)

![Physical memory footprint in MB. Kestrel 36.3, Flutter 102.8, Tauri 74.5, Electron 138.2.](docs/site/assets/benchmarks/footprint.png)

![Compressed app size in MB. Kestrel 1.03, Flutter 14.92, Tauri 15.63, Electron 95.32.](docs/site/assets/benchmarks/size.png)

**Package size depends on what ships.** The Kestrel ZIP uses shared
libraries installed on the host. The Electron ZIP includes its runtime.
Rebuilding the Tauri bundle for the repeat run reduced it to 3.03 MB.

### Repeat measurements · 19 December 2026

| Framework | Cold start | Physical footprint | Peak RSS | ZIP |
|---|---:|---:|---:|---:|
| Kestrel UI | 154.7 ms | 35.6 MB | 87.5 MB | 1.06 MB |
| Electron 33.4.11 | 315.1 ms | 130.6 MB | 382.7 MB | 95.27 MB |
| Tauri 2.13.1 | 453.5 ms | 74.1 MB | 108.4 MB | 3.03 MB |
| Flutter 3.50.1 | 221.0 ms | 105.1 MB | 138.0 MB | 14.91 MB |

These results cover one 390 × 844 screen. See the [method and raw data](bench/tempo/RESULTS.md)
for startup signals, process accounting and packaging details.

## Two apps to explore

| [Kestrel Music](docs/site/samples/kmusic.md) | [Kestrel Chat](docs/site/samples/chat.md) |
| --- | --- |
| [![Dark music library with album covers, a player and synced lyrics](docs/site/assets/shots/kmusic-playing.jpg)](docs/site/assets/shots/kmusic-playing.jpg) | [![Light chat window with replies, attachments and an outgoing message](docs/site/assets/shots/chat-composed.jpg)](docs/site/assets/shots/chat-composed.jpg) |
| Search your library, move the player or expand the lyrics. | Switch conversations, follow a quote or send a reply. |

Both apps have offline demos. [Try them in your browser](https://geronimocastano.github.io/kestrel-ui/examples/interactive/)
or run either app from the repository root with Kestrel UI installed.

```sh
kestrel run apps/kmusic/app.kes
kestrel run apps/chat/app.kes
```

For live services, read the [Spotify setup](docs/site/samples/kmusic.md)
and [WhatsApp account warning](docs/site/samples/chat.md). Both
integrations are unofficial. Chat uses a separate helper for WhatsApp.

## Platforms

| Target | Status | Native surface |
|---|---|---|
| macOS arm64 | Reference platform; CI and release builds | AppKit, Metal |
| Windows x64 | Build in CI; Wine smoke test | Win32, D3D12, Mica |
| Linux x86_64 | CPU suite and build in CI | SDL3, X11 or Wayland |
| iOS arm64 | Simulator and device packaging | UIKit, Metal, Liquid Glass |
| Android arm64 | Emulator packaging | Material controls, Android activity |

[What each platform ships](docs/site/guides/platform-shipping.md) covers the
engine and native surface. See the [package scripts](docs/site/reference/packaging.md)
for build options and platform limits.

## Building from source

```sh
make engine          # C11 engine and its tests
make test            # ctest
make test.kui        # Kestrel framework programs
make app             # Tempo
```

The [build reference](docs/site/reference/build.md) lists dependencies and
CMake options. Set `KESTREL_BIN=/path/to/kestrel` to choose another compiler.
[Tempo](apps/tempo) is the benchmark app.

## Documentation and community

- [Documentation](https://geronimocastano.github.io/kestrel-ui/)
- [App structure](docs/site/guides/app-structure.md)
- [Contributing](CONTRIBUTING.md)
- [Code of conduct](CODE_OF_CONDUCT.md)
- [Security](SECURITY.md)
- [Third-party notices](THIRD_PARTY_NOTICES.md)
- [Changelog](CHANGELOG.md)

For questions about Kestrel UI, contact [geronimocastanorozco@hotmail.com](mailto:geronimocastanorozco@hotmail.com).

Kestrel UI uses the [MIT license](LICENSE). Third-party components keep their own licences.
