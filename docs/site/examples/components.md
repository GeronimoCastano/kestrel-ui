# Live components

You can use each demo below in the browser. It runs on HTML, CSS and JavaScript.
The clip under it records the Kestrel version at 60 frames a second, and the
snippet above it comes from that app. Both use the same sizes, colours and
timing.

## Button

```kestrel
let add := ui.on(t => { t.count += 1 })?
column(width = ui.safeWidth, height = ui.safeHeight, gap = 18.0,
       fillColor = 0x0D0C11FF, align = ALIGN.center, justify = JUSTIFY.center,
       children = [
    text(f"Count {s.count}", size = 42.0, lineHeight = 1.2, textColor = 0xFFFFFFFF),
    button("Add one", add, key = "add", width = 200.0, height = 70.0,
           fontSize = 22.0, fillColor = 0xD0FF5AFF, hoverFillColor = 0xE2FF86FF,
           textColor = 0x0C0C11FF, radius = 35.0, cursor = 1,
           activeVisualScale = 0.97, transitionMs = 150.0,
           ease = PRESS_EASE, transitionFillEase = EASE),
])
```

<div class="kui-live" data-kui-live="button">
<p class="kui-live-title" data-kui-live-count aria-live="polite">Count 0</p>
<button type="button" class="kui-live-button" data-kui-live-add>Add one</button>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-button-press.png">
<source src="../../assets/clips/ui-button-press.mp4" type="video/mp4">
The rendered button example.
</video>

??? example "Complete Kestrel source · press.kes"

    ```kestrel title="press.kes"
    --8<-- "examples/ui/button/press.kes"
    ```

## Text input

```kestrel
class Notes {
    public var query : TextBinding
    new() { this.query = TextBinding("note-input", "Write a note") }
}

// in the view
s.query.input(width = 360.0, height = 54.0, paddingX = 14.0, fillColor = 0x1B1D24FF,
              textColor = 0xFFFFFFFF, fontSize = 18.0,
              borderColor = 0x4A4E58FF, borderWidth = 1.0, radius = 12.0,
              placeholderText = "Try typing here", placeholderColor = 0xAEB4C0FF)
```

A focused field takes an accent border and a soft glow. `focusColor` sets the
colour.

<div class="kui-live" data-kui-live="input">
<p class="kui-live-title">Write a note</p>
<input id="kui-live-input" class="kui-live-input" type="text" placeholder="Try typing here" autocomplete="off" aria-label="Write a note">
<p class="kui-live-status" data-kui-live-output aria-live="polite">Nothing typed yet</p>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-input-type.png">
<source src="../../assets/clips/ui-input-type.mp4" type="video/mp4">
The rendered text input example.
</video>

??? example "Complete Kestrel source · type.kes"

    ```kestrel title="type.kes"
    --8<-- "examples/ui/input/type.kes"
    ```

## Toggle

```kestrel
let flipped := ui.on(t => { t.reduceMotion = !t.reduceMotion })?
toggle("Reduce motion", s.reduceMotion, flipped, key = "toggle", fontSize = 18.0)
```

<div class="kui-live" data-kui-live="toggle">
<p class="kui-live-title">Preferences</p>
<div class="kui-live-row">
<span>Reduce motion</span>
<button type="button" class="kui-live-switch" role="switch" aria-checked="false" aria-label="Reduce motion"></button>
</div>
<p class="kui-live-status" data-kui-live-toggle-state aria-live="polite">Reduced motion is off</p>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-toggle-switch.png">
<source src="../../assets/clips/ui-toggle-switch.mp4" type="video/mp4">
The rendered toggle example.
</video>

??? example "Complete Kestrel source · switch.kes"

    ```kestrel title="switch.kes"
    --8<-- "examples/ui/toggle/switch.kes"
    ```

## Checkbox

```kestrel
this.notifications = CheckboxBinding("notifications", "Show notifications", false)
s.notifications.input(1, fontSize = 15.0)
```

<div class="kui-live" data-kui-live="checkbox">
<p class="kui-live-title">Preferences</p>
<label class="kui-live-check"><input type="checkbox" data-kui-live-checkbox><span>Show notifications</span></label>
<p class="kui-live-status" data-kui-live-checkbox-state aria-live="polite">Notifications are off</p>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-checkbox-check.png">
<source src="../../assets/clips/ui-checkbox-check.mp4" type="video/mp4">
The rendered checkbox example.
</video>

??? example "Complete Kestrel source · check.kes"

    ```kestrel title="check.kes"
    --8<-- "examples/ui/checkbox/check.kes"
    ```

## Slider

```kestrel
class Volume {
    public var level : SliderBinding
    new() { this.level = SliderBinding("volume", "Volume", 0.25, notches = 4.0) }
}

// in the view
s.level.input(1)
```

<div class="kui-live" data-kui-live="slider">
<p class="kui-live-title">Volume</p>
<div class="kui-slider">
<div class="kui-slider-head"><span>Volume</span><span data-kui-live-slider-value>0.25</span></div>
<div class="kui-slider-rail" data-kui-live-slider-rail role="slider" tabindex="0" aria-label="Volume" aria-valuemin="0" aria-valuemax="4" aria-valuenow="1"><i data-kui-live-slider-fill></i></div>
</div>
<p class="kui-live-status" data-kui-live-slider-status aria-live="polite">Low</p>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-slider-level.png">
<source src="../../assets/clips/ui-slider-level.mp4" type="video/mp4">
The rendered slider example.
</video>

??? example "Complete Kestrel source · level.kes"

    ```kestrel title="level.kes"
    --8<-- "examples/ui/slider/level.kes"
    ```

## Shape

```kestrel
let crest := smoothPath(points)
box(width = 320.0, height = 120.0, position = 3, clip = true, children = [
    shape(crest + "V120H0Z", fill = 0x2C93E6FF, position = 1, left = 0.0, top = 0.0),
    shape(crest, key = "crest", stroke = 0xFFFFFFFF, strokeWidth = 6.0, position = 1, left = 0.0, top = 0.0),
])
```

??? example "Complete Kestrel source · wave.kes"

    ```kestrel title="wave.kes"
    --8<-- "examples/ui/shape/wave.kes"
    ```

## Row and column

```kestrel
row(gap = 12.0, children = [
    box(width = 64.0, height = 64.0, radius = 12.0, fillColor = 0xFF6B6BFF),
    box(width = 64.0, height = 64.0, radius = 12.0, fillColor = 0x6BCB77FF),
    box(width = 64.0, height = 64.0, radius = 12.0, fillColor = 0x4D96FFFF),
])
```

<div class="kui-live" data-kui-live="layout" data-direction="row">
<div class="kui-live-layout">
<span class="kui-live-cell"></span>
<span class="kui-live-cell"></span>
<span class="kui-live-cell"></span>
</div>
<button type="button" class="kui-live-button kui-live-button-small" data-kui-live-direction>Switch to column</button>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-layout-reflow.png">
<source src="../../assets/clips/ui-layout-reflow.mp4" type="video/mp4">
The rendered row and column example.
</video>

??? example "Complete Kestrel source · reflow.kes"

    ```kestrel title="reflow.kes"
    --8<-- "examples/ui/layout/reflow.kes"
    ```

## Scrollable list

```kestrel
scroll(key = "tracks", width = 322.0, height = 188.0, padding = 11.0,
       gap = 8.0, radius = 16.0, fillColor = 0x15171DFF,
       scrollbar = 1, scrollbarColor = 0x3A3F4AFF, children = [
    item(1, "Harbor Lights", 0xFF6B6BFF),
    item(2, "Golden Waves", 0xFFB648FF),
    // ...
])
```

<div class="kui-live" data-kui-live="list">
<p class="kui-live-title">Library</p>
<div class="kui-library" data-kui-live-list tabindex="0" aria-label="Library tracks">
<div class="kui-library-item" style="--dot:#ff6b6b"><i></i>1. Harbor Lights</div>
<div class="kui-library-item" style="--dot:#ffb648"><i></i>2. Golden Waves</div>
<div class="kui-library-item" style="--dot:#6bcb77"><i></i>3. Northern Corners</div>
<div class="kui-library-item" style="--dot:#4d96ff"><i></i>4. Saltwater Rooms</div>
<div class="kui-library-item" style="--dot:#b57aff"><i></i>5. Quiet Lights</div>
<div class="kui-library-item" style="--dot:#ff7eb6"><i></i>6. Kite Season</div>
<div class="kui-library-item" style="--dot:#56d6c9"><i></i>7. Paper Engines</div>
<div class="kui-library-item" style="--dot:#d0ff5a"><i></i>8. Lowlands</div>
</div>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-list-scroll.png">
<source src="../../assets/clips/ui-list-scroll.mp4" type="video/mp4">
The rendered scrollable list example.
</video>

??? example "Complete Kestrel source · scroll.kes"

    ```kestrel title="scroll.kes"
    --8<-- "examples/ui/list/scroll.kes"
    ```

## Motion

```kestrel
let MOVE_EASE := cubicBezier(0.32, 0.72, 0.0, 1.0)
box(width = 320.0, height = 8.0, radius = 4.0, clip = true,
    fillColor = 0x2C2F38FF, children = [
    box(width = 320.0, height = 8.0, radius = 4.0, fillColor = 0xD0FF5AFF,
        transformOriginX = 0.0, scaleX = if s.playing then 1.0 else 0.003,
        transitionMs = 500.0, ease = MOVE_EASE),
])
```

The bar scales from its left edge, so the layout stays put while it moves.

<div class="kui-live" data-kui-live="motion">
<p class="kui-live-title" data-kui-live-state aria-live="polite">Paused</p>
<div class="kui-live-progress" role="progressbar" aria-label="Progress" aria-valuemin="0" aria-valuemax="100" aria-valuenow="0"><i data-kui-live-bar></i></div>
<button type="button" class="kui-live-button" data-kui-live-play>Play</button>
</div>

<video class="kui-clip" controls muted loop playsinline preload="metadata" poster="../../assets/clips/ui-motion-ease.png">
<source src="../../assets/clips/ui-motion-ease.mp4" type="video/mp4">
The rendered motion example.
</video>

??? example "Complete Kestrel source · ease.kes"

    ```kestrel title="ease.kes"
    --8<-- "examples/ui/motion/ease.kes"
    ```
