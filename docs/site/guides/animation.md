# Animation and motion

The engine transitions numeric style properties when their inputs change.
Every builder accepts `transitionMs`, `ease` and property toggles such as
`transitionOpacity`, `transitionTransform`, `transitionRadius` and
`transitionLayout`. Curves are `Ease(x1, y1, x2, y2)` values; `EASE`,
`EASE_IN`, `EASE_OUT`, `EASE_IN_OUT` and `LINEAR` are the common constants.

`ui.animate(key, target, ms = 250.0, ease = EASE)` eases any number that the
engine cannot transition, such as a title counter. It starts from the current
value when the target changes and marks the scene as moving until it arrives.
`ui.now` is the scene time in milliseconds. In headless runs the clock uses
`KUI_FRAME_MS` and is deterministic.

`kui.sketch` provides keyframes and state helpers, including
`keyframes`, `Keyframes` and `sketch`. Prefer a transition for layout, colour,
opacity and transforms; use a keyframe or `ui.animate` for numbers and
non-style state. Do not animate a value the engine is also transitioning.

`look().motionMs` and `look().motionEase` give the platform's ordinary motion.
The docs respect `prefers-reduced-motion` by showing a poster and a play button
for each clip; apps can read `reducedMotion(app)` from `kui.session`.

Try the [live motion example](../examples/components.md#motion).
