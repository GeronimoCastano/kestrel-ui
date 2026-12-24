# Animation and motion

The engine transitions numeric style properties when their inputs change.
Every builder accepts `transitionMs`, `ease` and property toggles such as
`transitionOpacity`, `transitionTransform`, `transitionRadius` and
`transitionLayout`. Curves are `Ease(x1, y1, x2, y2)` values; `EASE`,
`EASE_IN`, `EASE_OUT`, `EASE_IN_OUT` and `LINEAR` are the common constants.

A fill can follow a curve of its own with `transitionFillEase`, as a CSS
`transition` list gives each property its timing. Text and border colours fade
with the fill.

`ui.animate(key, target, ms = 250.0, ease = EASE)` eases any number that the
engine cannot transition, such as a title counter. It starts from the current
value when the target changes and marks the scene as moving until it arrives.
`ui.now` is the scene time in milliseconds. In headless runs the clock uses
`KUI_FRAME_MS` and is deterministic.

For things that never come to rest, such as a clock, a game or a simulation,
give `run` an `onFrame`. It runs before each `view` with the milliseconds since
the last frame. Return `true` to be called again for the next frame, and `false`
to let the app rest until something happens.

```kestrel
function advance(mut s : Game, app : AppRef, elapsedMs : double) : Bool or Error with Effects {
    if !s.paused { s.move(elapsedMs / 1000.0) }
    !s.paused
}

run("Game", 480, 320, Game(), view, onFrame = advance)?
```

`kui.sketch` provides keyframes and state helpers, including
`keyframes`, `Keyframes` and `sketch`. Prefer a transition for layout, colour,
opacity and transforms; use a keyframe or `ui.animate` for numbers and
non-style state. Do not animate a value the engine is also transitioning.

`look().motionMs` and `look().motionEase` give the platform's ordinary motion.
The docs respect `prefers-reduced-motion` by showing a poster and a play button
for each clip.

The engine follows the system's reduced motion setting on macOS, iOS, Windows
and Android. Transitions that move, scale, blur or resize a node then jump to
the end, while colour and opacity still fade. Apps read the setting with
`reducedMotion(app)` from `kui.session` and turn off motion of their own.

Try the [live motion example](../examples/components.md#motion).
