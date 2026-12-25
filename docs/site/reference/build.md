# Build targets and options

## Run the counter from source

Use a terminal in the folder containing your projects. Install Git, Rust with Cargo,
a C/C++ toolchain and the dependencies below. On macOS, install the Xcode command
line tools and use Homebrew for the libraries.

```sh
brew install cmake ninja pkgconf sdl3 freetype harfbuzz libunibreak fribidi sqlite3
```

On Linux, install CMake, Ninja, pkg-config and development packages for SDL3,
FreeType, HarfBuzz, libunibreak, FriBidi, SQLite and libcurl. If your distribution
only offers SDL2, see the SDL3 build in the
[Linux CI job](https://github.com/GeronimoCastano/kestrel-ui/blob/main/.github/workflows/ci.yml).

Keep the compiler and UI checkouts side by side. Skip either clone if you
already have that checkout.

```sh
git clone https://github.com/GeronimoCastano/kestrel.git
git clone https://github.com/GeronimoCastano/kestrel-ui.git
cargo build --release --manifest-path kestrel/Cargo.toml
cd kestrel-ui
make counter
./build/counter
```

Click the lime button to increment the count. The [first app guide](../getting-started/first-app.md)
explains the source. If the compiler lives elsewhere, use
`make counter KESTREL_BIN=/path/to/kestrel`.

## Build targets

`make` alone builds the engine.

| Target | What it does |
|---|---|
| `make all`, `make engine` | Configure and build the engine with CMake |
| `make counter` | Build the counter example |
| `make app` | Build Tempo |
| `make run` | Build Tempo and open it |
| `make dev` | Rebuild the app named by `APP=path/to/app.kes` on each save and keep its state and window. Development only; see [Hot reload in development](../guides/hot-reload.md) |
| `make app.chat`, `make app.kmusic` | Build Kestrel Chat or Kestrel Music |
| `make app.chat.bridge` | Build the Rust helper that links Chat to WhatsApp |
| `make apps.mac` | Build the Kestrel Chat and Kestrel Music bundles in `build/apps`, replacing the ones there |
| `make test` | Run the engine tests |
| `make test.kui` | Run the framework tests |
| `make test.updates` | macOS and Linux: publish releases to a local server and let a packaged app update itself |
| `make test.crashes` | macOS and Linux: crash a packaged app in several ways and send the reports to a local server |
| `make test.live` | Hold an app's live connection to a pretend server on this computer |
| `make test.outbox` | Send an app's stored changes to a pretend server that fails on this computer |
| `make test.agents` | Call the tools of an app as AI agents and scripts do |
| `make test.reader` | Use an app as the screen reader Orca does; Linux only, inside a display and a session bus |
| `make test.signin` | Sign an app in and out through a pretend server on this computer |
| `make test.tools` | Run the Python tool tests |
| `make test.sanitize` | Run the CPU tests with AddressSanitizer and UBSan |
| `make verify` | Run the engine, framework, update, crash and sign-in tests |
| `make docs.build` | Build this site |
| `make docs.check` | Build the site and check its local links |
| `make docs.examples` | Compile the documentation examples and compare their clips byte for byte. `CLIP_CHECK="--min-ssim 0.995"` compares frames instead, for another macOS version |
| `make docs.coverage` | Check that the reference is complete and current |
| `make docs.reference` | Rewrite the generated reference pages |
| `make clean` | Delete the build directory |

| CMake option | Default | Effect |
|---|---|---|
| `KUI_SANITIZERS` | `OFF` | Build CPU tests with AddressSanitizer and UBSan |
| `KUI_APPKIT_PROTOTYPE` | `OFF` | AppKit measurement prototype without SDL video |

See the [platform guide](../guides/platform-shipping.md) and
[packaging reference](packaging.md) for other targets. `KESTREL_BIN` selects the
compiler and `BUILD` selects the build directory.

`make docs.coverage` fails when a target or CMake option is missing from this page.
