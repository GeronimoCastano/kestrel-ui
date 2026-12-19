# Benchmarks

Tempo is the same 390 x 844 screen in Kestrel, Electron, Tauri and Flutter. We
ran five fresh processes per stack on 17 December 2026 on a MacBook Pro M2 Max
(32 GB), macOS 27 arm64. The numbers are medians. Read the full
[method and source](https://github.com/GeronimoCastano/kestrel-ui/blob/main/bench/tempo/RESULTS.md).

![Cold start in milliseconds](assets/benchmarks/startup.png)

![Physical footprint in MB](assets/benchmarks/footprint.png)

![Original compressed app sizes in MB](assets/benchmarks/size.png)

The table gives the values in the film. The [repeat run](#repeat-run-on-19-december-2026)
uses a smaller Tauri bundle.

| Stack | Cold start | Peak RSS | Memory footprint | Package |
|---|---:|---:|---:|---:|
| Kestrel UI | 155 ms | 88.7 MB | 36.3 MB | 1.03 MB |
| Electron 33.4.11 | 395 ms | 385.7 MB | 138.2 MB | 95.32 MB |
| Tauri 2.13.1 | 511 ms | 109.3 MB | 74.5 MB | 15.63 MB |
| Flutter 3.50.1 | 268 ms | 133.5 MB | 102.8 MB | 14.92 MB |

Cold start is from spawn to the ready file: after the first presented frame
for Kestrel, after fonts and two animation frames for Electron and Tauri, and
after the first frame for Flutter. Peak RSS sums the process tree every 10 ms
until 300 ms after ready. Memory footprint is the macOS physical footprint of the
process tree at that point, and it is the number in the launch film. Package size is a `zip -9` of the shipped bundle.

This is the app-tier benchmark, not a throughput claim. Idle CPU, input latency,
frame time and scroll jank are not measured. The comparison apps are minimal
ports of the same screen. Reproduce with `python3 bench/tempo/measure.py --runs 5 --out build/tempo-results.json` after building the four bundles.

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
