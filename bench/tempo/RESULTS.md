# Tempo on four stacks

Same screen (`apps/tempo`, the 390 x 844 Tempo design), same Mac, five fresh runs per
stack, median. Measured 17 Dec 2026 on the MacBook Pro M2 Max, macOS 27 arm64.

| Stack | Cold start | Peak RSS | Physical footprint | Package |
|---|---:|---:|---:|---:|
| Kestrel (release) | 155 ms | 88.7 MB | 36.3 MB | 1.03 MB |
| Electron 33.4.11 | 395 ms | 385.7 MB | 138.2 MB | 95.32 MB |
| Tauri 2.13.1 | 511 ms | 109.3 MB | 74.5 MB | 15.63 MB |
| Flutter 3.50.1 | 268 ms | 133.5 MB | 102.8 MB | 14.92 MB |

Ratios (other stack / Kestrel):

| Stack | Start | RSS | Footprint | Package |
|---|---:|---:|---:|---:|
| Electron | 2.55x faster | 4.35x lower | 3.81x lower | 92.5x smaller |
| Tauri | 3.30x faster | 1.23x lower | 2.05x lower | 15.2x smaller |
| Flutter | 1.73x faster | 1.50x lower | 2.83x lower | 14.5x smaller |

## What was measured

- `bench/tempo/measure.py` is the harness; raw samples are in `bench/tempo/result.json`.
- Cold start is spawn to the app's ready file. Kestrel writes it after its first presented
  frame; Electron's `bench/electron/main.js` after `loadFile`, fonts ready and two animation
  frames; Tauri's Rust `ready` command after fonts ready and two animation frames; Flutter
  writes it in a post-frame callback after the first frame.
- RSS is the peak sum of the process tree sampled every 10 ms until 300 ms after ready.
- Footprint is the sum of `vmmap -summary` "Physical footprint" over the tree at ready + 300 ms.
  Electron includes its main, GPU, utility and renderer helpers; Tauri includes the new
  WebKit GPU/WebContent/Networking XPC processes (parented to launchd, not the app); Kestrel
  and Flutter are one process each.
- Package is `zip -qry -9` of the shipped app bundle. Electron's stage adds the Tempo page and
  the assets it loads to the Electron distribution; the others bundle their web/app assets.
- The Tauri and Flutter apps are minimal single-screen ports of the same Tempo page:
  `bench/tempo/tauri` (Tauri 2, system WKWebView) and `bench/tempo/flutter` (Flutter 3.50.1,
  one `main.dart`, macOS release, sandbox disabled for the ready-file handshake). Both were
  opened and screenshotted to confirm they draw Tempo.
- This is the app-tier startup, memory and package table. Idle CPU, input latency and
  scroll jank are not measured here.

## Repeat run on 19 December 2026

Five fresh launches per stack on the same Mac gave these medians. The
launch film shows the 17 December run above. Rebuilding Tauri with the
staged Tempo page and its assets changed its package size substantially.

| Stack | Cold start | Peak RSS | Physical footprint | ZIP |
|---|---:|---:|---:|---:|
| Kestrel UI | 154.7 ms | 87.5 MB | 35.6 MB | 1.06 MB |
| Electron 33.4.11 | 315.1 ms | 382.7 MB | 130.6 MB | 95.27 MB |
| Tauri 2.13.1 | 453.5 ms | 108.4 MB | 74.1 MB | 3.03 MB |
| Flutter 3.50.1 | 221.0 ms | 138.0 MB | 105.1 MB | 14.91 MB |

The Kestrel ZIP relies on the development machine’s shared libraries.
The Electron ZIP includes the runtime and page assets. These archive sizes
depend on the bundling choices. Tauri’s WebKit helpers contribute to physical
footprint, but the RSS sampler does not sum those independent processes
with the app at each interval.

[Raw samples](result-2026-12-19.json)

## Reproduce

```sh
# From the repository root with the engine dependencies, Node, Rust, Flutter and Python psutil installed
python3 bench/tempo/prepare.py
(cd bench/electron && npm ci)
(cd bench/tempo/tauri && npm ci && npx tauri build --bundles app)
(cd bench/tempo/flutter && flutter build macos --release)
python3 bench/tempo/measure.py --runs 5 --out build/tempo-results.json
```
