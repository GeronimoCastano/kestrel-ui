# Install Kestrel UI

Kestrel UI 1.0.0 targets Kestrel 0.7.0. The combined installation includes
the compiler and UI libraries. With both installed, `kestrel run` compiles
and opens a window from a single `.kes` file.

## Homebrew on macOS and Linux

The command below needs a tap with both `kestrel` and `kestrel-ui`. If
`brew info GeronimoCastano/kestrel/kestrel-ui` cannot find the formula,
use the [source build](../reference/build.md) until the tap is updated.

```sh
brew install GeronimoCastano/kestrel/kestrel
```

After the combined formula is installed, try a window that displays the initial count.

```kestrel
import kui.app.{run, Ui}
import kui.ui.{Node, column, text}

class Counter {
    public var count : Int
    new() { this.count = 0 }
}

function view(s : Counter, mut ui : Ui[Counter]) : Node or Error =
    column(width = ui.safeWidth, height = ui.safeHeight, fillColor = 0x0C0C11FF,
           children = [text(f"Count {s.count}", textColor = 0xFFFFFFFF)])

run("Counter", 320, 180, Counter(), view)?
```

Save it as `app.kes` and run it from that folder.

```sh
kestrel run app.kes
```

The Homebrew wrapper points `kestrel` at the installed KUI modules and libraries.
`brew upgrade kestrel` updates the compiler and KUI together.

## What is installed

- `bin/kestrel` is the compiler, wrapped with the KUI source and library paths.
- `share/kestrel-ui/kui/` holds the KUI modules an app imports.
- `lib/libkui.a`, `libyogacore.a` and `libkui_quickjs.a` are the engine libraries.
- `share/kestrel-ui/engine/include/kui/` holds the C ABI headers.

## Building from source

Building the engine and the apps from this repository is the contributor path.
See the [build reference](../reference/build.md) for `make engine`, the tests
and the platform package lists.

Next: [your first app](first-app.md) builds the counter from an empty window.
