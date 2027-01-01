# Environment variables

The C engine reads `KUI_*` variables. They are development and test controls: a
shipped app needs none of them. A variable marked "set" takes effect with any
value. `make docs.coverage` fails when the source reads a variable this page does
not list, or when the page lists one the source no longer reads.

## Headless runs and capture

| Variable | Value | Effect |
|---|---|---|
| `KUI_HEADLESS` | `1` | Run without a visible window. The app database opens in memory unless its own variable names a file |
| `KESTREL_TEST_FOLDER` | folder | `kestrel test` sets it to an empty folder for each test. Databases, documents, caches and preferences go there, and secrets stay in memory |
| `KUI_PREFERENCES_DB` | path | On Windows and Linux, keep saved preferences in this SQLite file instead of the user's data folder. `KUI_HEADLESS` keeps them in memory otherwise |
| `KUI_HEADLESS_OFFSCREEN` | `1` | With `KUI_HEADLESS`, create no hidden window either. Launches faster; native controls are unavailable. A headless run on a machine without a display works this way by itself |
| `SDL_AUDIO_DRIVER` | `dummy` | SDL reads this one. With `KUI_HEADLESS`, `Recorder` then records through SDL's silent device instead of writing silence itself |
| `KUI_FRAMES` | count | Stop after this many frames |
| `KUI_FRAME_MS` | milliseconds | Advance the clock by a fixed step each frame, so a run is repeatable |
| `KUI_SCALE` | 1 to 4 | Pixels per point in the rendered output |
| `KUI_SNAPSHOT` | file | Write the last frame as a PNG |
| `KUI_SNAPSHOT_DIR` | folder | Write every frame as `frame-00000.png` and up |
| `KUI_SNAPSHOT_FROM` | frame number | First frame that `KUI_SNAPSHOT_DIR` keeps |
| `KUI_TREE` | file | Write the last frame's nodes as JSON: key, role, label, frame and state |
| `KUI_TREE_PRECISE` | set | Write node frames with full precision instead of one decimal |
| `KUI_INSPECT_TREE` | file | Refresh the element tree after every app frame. Choose a private path because labels can contain user input. |
| `KUI_PROFILE` | set | Report view, draw and layout times in milliseconds, cumulative renderer allocations, component builds and cache hits to stderr. |
| `KUI_ONE_WINDOW` | set | Show the windows of `ui.window` as pages, as a phone does |
| `KUI_BOUNCE` | `1` or `0` | Turn the lists of iOS, which a finger pulls past their edges, on or off |
| `KUI_EDGE_BACK` | `1` or `0` | Turn the swipe back of iOS from the edge on or off, to try it on a computer with a touch screen |
| `KUI_NO_MEMO` | set | Rebuild all memoized subtrees for comparison. |
| `KUI_TRACE_EVENTS` | set | Trace routed listeners and key positions to stderr. Use only with non-sensitive input. |
| `KUI_AGENTS` | `screen` | Let an AI agent read and use the window of any app, as `offer(.., screen = true)` does. |
| `KUI_HTTP_LIVE` | set | Let a headless run reach the network. Without it, requests settle at once with status 0 |
| `TMPDIR`, `TEMP` | folder | The system sets one of them. A headless run with `KUI_HTTP_LIVE` keeps downloaded pictures there, in `kestrel-ui-pictures`, and not in the cache of the app |
| `KUI_LIVE` | file descriptor | With `KUI_HEADLESS`, run in real time, read input lines from standard input and write each changed frame to this descriptor. The editor preview uses it |
| `KUI_CLEAR_COLOR` | `RRGGBB` | Colour behind the app's own content |

## Input

| Variable | Value | Effect |
|---|---|---|
| `KUI_SCRIPT` | file | Replay JSON lines of pointer, key, text, scroll and wait events |
| `KUI_SIGNIN_FILE` | file | Write the sign-in page of `kui.signin` to this file and open no browser |
| `KUI_EXIT_AFTER_SCRIPT` | set | Stop when the script ends |
| `KUI_POINTER` | `x,y` | Headless only: hold the pointer at this point |
| `KUI_POINTER_DELAY` | frames | Let the pointer of `KUI_POINTER` arrive after this many frames |
| `KUI_PRESS` | set | Headless only: hold the node under `KUI_POINTER` pressed |
| `KUI_PLAYER_LIVE` | set | Headless only: play the real file of a `kui.player.Player` instead of a pretend minute |
| `KUI_KEEP_SCENE` | set | Headless only: draw the last scene again while only the engine animates, as a window does. Without it a headless run calls the view for each frame |
| `KUI_WEB_LIVE` | set | Headless only: load the real pages of a `kui.web.WebPage` instead of pretending that they loaded. The run waits up to 8 seconds for each, and snapshots show them |
| `KUI_STORE_PRETEND` | `1` | Give a `kui.store.Store` a pretend store, on any system and with a window too |
| `KUI_FLICK_TEST` | `x,y` | macOS: send a trackpad flick at this point every four seconds |

## Window and appearance

| Variable | Value | Effect |
|---|---|---|
| `KUI_WINDOW_WIDTH`, `KUI_WINDOW_HEIGHT` | points | Open the window at this size |
| `KUI_WINDOW_X`, `KUI_WINDOW_Y` | screen points | Place the window's top-left corner. Set both |
| `KUI_WINDOW_SCALE` | 1 to 4 | Multiply the window size |
| `KUI_WINDOW_BACKGROUND` | `1` or `0` | Open the window behind others, or not. Runs with a script, snapshot, tree, frame count or ready file open behind by default |
| `KUI_FULLSCREEN` | `1` | Open in fullscreen |
| `KUI_DPR` | number | A value of 1 or less asks for a standard-density window on a high-density screen |
| `KUI_TARGET_HZ` | frames per second | Override the frame rate target |
| `KUI_SYSTEM_THEME` | `light` or `dark` | Report this system theme to the app |
| `KUI_LANGUAGES` | tags such as `de-CH,en` | Give the app these languages instead of the system's |
| `KUI_REGION` | such as `DE 0 24` | Give the app this region, first weekday with 0 for Monday, and 12 or 24 hour clock instead of the system's |
| `KUI_MIRROR` | `1` | Show the app from right to left, as a person who reads Arabic or Hebrew sees it, to try it before you have a translation |
| `KUI_LIGHT` | `1` | Start in the light theme |
| `KUI_ACCENT` | `RRGGBB` | Use this accent colour instead of the system's |
| `KUI_REDUCED_MOTION` | `1` or `0` | Turn reduced motion on or off, whatever the system setting says |
| `KUI_NATIVE_SCROLL` | `0` | macOS and iOS: scroll in the engine instead of a platform scroll view |

## Fonts and text

| Variable | Value | Effect |
|---|---|---|
| `KUI_FONT` | file | Replace the default font |
| `KUI_SANS_FONT`, `KUI_SERIF_FONT` | file | Replace the sans-serif or serif family |
| `KUI_SYSTEM_FONT`, `KUI_SYSTEM_MONO_FONT` | file | Replace the system family or its monospaced one |
| `KUI_BOLD_SCALE` | number, default 0.25 | Strength of the synthetic bold for a font file without a bold weight |
| `KUI_TEXT_GAMMA` | number, default 1 | Coverage curve of the glyph masks |
| `KUI_TEXT_PLATFORM` | `1` | Rasterise glyphs with the platform's text renderer where the engine supports it |
| `KUI_TEXT_ONLY` | `1` | Draw the text and leave out everything else |

## Rendering

| Variable | Value | Effect |
|---|---|---|
| `KUI_IMAGE_BACKGROUND` | `1` | With `KUI_HEADLESS`, load large pictures in the background, as a window does. Without it a headless run waits for each picture, so a snapshot shows them all |
| `KUI_SOFTWARE` | `1` | Use the software renderer even when a GPU is available |
| `KUI_COMPOSITING_SPACE` | `display-p3` | Blend colours in Display P3 |
| `KUI_DRAWABLES` | `3` | Apple platforms: keep three frame buffers instead of two |
| `KUI_GPU_PROBE` | `flat` or `full` | Metal: shade each quad with its plain colour, or with the full program, to measure shader cost |
| `KUI_PACE_LEGACY` | set | iOS 17 and later: use the older display link for frame pacing |

## Files and services

| Variable | Value | Effect |
|---|---|---|
| `KUI_DATA_DIR` | folder | App data directory |
| `KUI_STORAGE_PATH` | file | Where the optional QuickJS host keeps web storage |
| `KUI_GIT_DIR` | folder | Repository for a Git command that names no folder |

Packaged Linux apps also read the variables that package formats set, to learn
[how they can update](../guides/updates.md): `APPIMAGE` and `APPDIR` from an
AppImage, and `SNAP` from a Snap.

## Measurements and traces

Traces go to standard error unless the entry says otherwise.

| Variable | Value | Effect |
|---|---|---|
| `KUI_READY_FILE` | file | Write `ready` to this file after the first presented frame |
| `KESTREL_HOT_WINDOW` | file | Development only (`make dev` sets it). Open the window where this file's position and size say, and write them back when the window closes. SIGINT and SIGTERM end the run as a window close does |
| `KUI_HOLD_MS` | milliseconds | Sleep once after the first frame, so a tool can inspect the process |
| `KUI_FRAME_METRICS` | set | Print layout, render and GPU wait times of each frame as JSON on standard output. Waits for the GPU |
| `KUI_REDRAW` | set | Draw every frame, including those that match what the window already shows. Compares and measures drawing |
| `KUI_FRAME_SAMPLES` | 2 to 240 | Render each frame this many times and print the p50 and p95 times on standard output |
| `KUI_INPUT_METRICS` | file | Write input-to-frame latency samples with p50 and p95 at exit |
| `KUI_FRAME_LOG` | set | Print a timestamp, CPU time and waits for each frame |
| `KUI_QUAD_CENSUS` | set | Print the quads and pixels drawn by kind, once every 120 frames |
| `KUI_START_TRACE` | set | Print how long each part of startup takes |
| `KUI_ANIM_TRACE` | set | Print what keeps the app animating and which fill transitions restart |
| `KUI_LAYOUT_TRACE` | set | Print the nodes whose layout input changed |
| `KUI_COLLECT_TRACE` | set | Print details while the renderer collects a frame |
| `KUI_ATLAS_TRACE` | set | Print glyph atlas resets |
| `KUI_FOCUS_TRACE` | set | Print focus changes |
| `KUI_HOVER_TRACE` | set, or `all` | Print hover changes, or the whole hover path |
| `KUI_WHEEL_TRACE` | set | Print wheel events |
| `KUI_SCROLL_TRACE` | set | macOS: print what the platform scroll views do |
| `KUI_SCROLL_LIVE` | set | iOS: use the scroll view's latest offset instead of the one sampled for the frame |
| `KUI_SCRIPT_TRACE` | set | Print script targets that were not found and where each press landed |
| `KUI_OPACITY_TRACE` | node key | Print this node's opacity transition |
| `KUI_ROTATE_TRACE` | node key | Print this node's rotation transition |
| `KUI_MACOS_AX_DUMP` | file | Write the accessibility tree of a native alert |

The AppKit measurement prototype (`KUI_APPKIT_PROTOTYPE` in CMake) also reads
`KUI_APPKIT_DUMP`, a file for its first frame, and `KUI_PROTO_CGIMAGE`, which
draws through a `CGImage` instead of an `IOSurface`.

## Sample apps

| Variable | Value | Effect |
|---|---|---|
| `KMUSIC_DB` | file | Kestrel Music's database |
| `KMUSIC_CLIENT_ID` | client id | Spotify client id to use instead of the one typed in the app |
| `KMUSIC_SOLOIST` | file | The local player program |
| `KMUSIC_AUTH_URL_FILE` | file | Write the sign-in address to this file instead of opening a browser |
| `KMUSIC_LOG` | file | Append failed requests |
| `KMUSIC_TRACE` | file | Append every response, with the bodies in files beside it. These hold account data |
| `CHAT_DB`, `CHAT_DEMO_DB` | file | Kestrel Chat's database, and the one of its demo |
| `CHAT_BRIDGE` | file | The helper program that links Chat to WhatsApp |

## Compiler

The compiler reads `KESTREL_LIBRARY_PATH`: a path-list of extra module roots,
tried after project-local files. Point it at a Kestrel UI checkout that holds
`kui/` and `import kui.app` resolves from any workspace. The VS Code extension
sets this from `kestrel.uiPath` or a nearby `kestrel-ui` folder.
