# Gestures and input

Pointer and touch events reach the nearest node with a message. `button`, `box`
and `input` accept `msg`; `ui.on` in `kui.app` registers the handler.
`kui_event_*` readers in `kui.session` expose position, pointer id,
keyboard modifiers, text, scroll deltas and http results for advanced loops.

Useful event kinds include pointer down, move, up, scroll, key down, text,
IME preedit and commit, long press, swipe, pan and pinch. The desktop mouse and
trackpad feed the same pointer path as touch where possible. `eventPointX` and
`eventPointY` return local coordinates; `eventX/Y` are global.

For a drag use pointer-down, pointer-move and pointer-up. They come from a mouse and from a finger alike.
Inside a list, say as the finger lands that the drag is yours, or the list scrolls with it and you get a
pointer-cancel:

```kestrel ignore
ui.events.on("knob", Kind.PointerDown, (_s, e) => { e.capturePointer() })
ui.events.on("knob", Kind.PointerMove, (s, e) => { s.turnTo(e.x, e.y) })
```

A control with its own `onEvent` calls `holdTouch(app, upDown = false)` from `kui.session` instead. This one
keeps sideways drags, and a drag up or down still scrolls the page.

A finger that rests for half a second is a long press, and reaches the `Kind.ContextMenu` handlers as a
right-click does. Once the finger has moved eight points it is a drag, however slow.

Keep the active pointer id while several fingers can be present. `gesture.atan2Degrees` and
`unwrapAngleDelta` help a dial keep a continuous angle across the seam.
During a pinch `eventScale` tells how far the fingers are apart, compared with the
start: `2.0` is twice as far. `eventPointX(app) - eventDx(app) / 2.0` is the middle
between them, on a touch screen and on a trackpad.

Keyboard shortcuts use `shortcut(app, key, mods, msg)` and the `MOD_*` bits.

`ui.settings(handler)` opens your settings with Cmd+, on a Mac and Ctrl+, elsewhere. It adds
**Settings…** to the application menu on macOS and to the File menu on Windows. An app with its own
event loop calls `settingsCommand(app, msg)` once instead.

Focus moves with Tab and Shift-Tab, activation with Enter or Space, and Escape
reaches the active sheet. Native text input already routes IME preedit and
commit events to the focused field.
