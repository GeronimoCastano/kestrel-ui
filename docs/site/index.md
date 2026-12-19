---
hide:
  - toc
---

<div class="kui-hero" markdown="1">
<div markdown="1">
<span class="kui-eyebrow">Native UI framework</span>
# Interfaces that feel at home everywhere.

Write layout, styling and event handlers in Kestrel. Build native apps for
macOS, Windows, Linux, iOS and Android without bundling a browser.

<div class="kui-actions" markdown="1">
<a class="kui-button" href="getting-started/install/">Install</a>
<a class="kui-button secondary" href="getting-started/first-app/">Build your first app</a>
</div>
</div>
<video id="launch-film" class="kui-hero-film" controls playsinline preload="metadata" poster="assets/poster.jpg" aria-label="Kestrel UI launch film">
<source media="(max-width: 760px)" src="assets/kestrel-ui-720p60.mp4" type="video/mp4">
<source src="assets/kestrel-ui-film.mp4" type="video/mp4">
<a href="assets/kestrel-ui-film.mp4">Watch the Kestrel UI launch film</a>
</video>
</div>

## The whole app

<div class="kui-cards" markdown="1">
<div class="kui-card kui-reveal" markdown="1">
### One source

macOS, Windows, Linux, iOS and Android use the same Kestrel view code.
</div>
<div class="kui-card kui-reveal" markdown="1">
### Native pixels

The engine owns layout, text shaping, input, animation and accessibility.
Liquid Glass, Material and Mica are used where the platform has them.
</div>
<div class="kui-card kui-reveal" markdown="1">
### Tempo on an M2 Max

Our [five-run benchmark](benchmarks.md) measured a median cold start of 155 ms for one screen.
</div>
</div>

```kestrel title="counter.kes"
--8<-- "examples/getting-started/counter.kes"
```

[Build this counter](getting-started/first-app.md) in seven steps, or
[try the controls in your browser](examples/components.md) and compare them
with recordings of the native examples.

## Platforms

| Target | Surface | What v1 ships |
|---|---|---|
| macOS arm64 | AppKit, Metal | Window, menus, native controls, packaging |
| Windows x64 | Win32, D3D12 | Mica window material, native controls, packaging |
| Linux x86_64 | SDL3, X11 and Wayland | Window, CPU and GPU paths, package scripts |
| iOS arm64 | UIKit, Metal | Liquid Glass controls, simulator and device packaging |
| Android arm64 | Android activity | Material controls, emulator packaging |

The [platform guide](guides/platform-shipping.md) lists the exact checks and
limits. [Benchmarks](benchmarks.md) gives the hardware, method and raw results.

## Get going

- [Install](getting-started/install.md) the compiler and build the engine.
- [Try the interactive Music and Chat demos](examples/interactive.md).
- Read the [app structure](guides/app-structure.md) guide.
- Browse the [framework reference](reference/kui/index.md).
- See the [changelog](changelog.md) and [FAQ](faq.md).
