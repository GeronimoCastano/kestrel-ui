# Gestures and input

Pointer and touch events reach the nearest node with a message. `button`, `box`
and `input` accept `msg`; `ui.on` in `kui.app` registers the handler.
`kui_event_*` readers in `kui.session` expose position, pointer id,
keyboard modifiers, text, scroll deltas and http results for advanced loops.

Useful event kinds include pointer down, move, up, scroll, key down, text,
IME preedit and commit, long press, swipe, pan and pinch. The desktop mouse and
trackpad feed the same pointer path as touch where possible. `eventPointX` and
`eventPointY` return local coordinates; `eventX/Y` are global.

For a drag use pointer-down and pointer-move, and keep the active pointer id
while several fingers can be present. `gesture.atan2Degrees` and
`unwrapAngleDelta` help a dial keep a continuous angle across the seam.
During a pinch `eventScale` tells how far the fingers are apart, compared with the
start: `2.0` is twice as far. `eventPointX(app) - eventDx(app) / 2.0` is the middle
between them, on a touch screen and on a trackpad.

`kui.scroll` owns nested scroll state so children can consume a drag
before a parent does.

Keyboard shortcuts use `shortcut(app, key, mods, msg)` and the `MOD_*` bits.

`ui.settings(handler)` opens your settings with Cmd+, on a Mac and Ctrl+, elsewhere. It adds
**Settings…** to the application menu on macOS and to the File menu on Windows. An app with its own
event loop calls `settingsCommand(app, msg)` once instead.

Focus moves with Tab and Shift-Tab, activation with Enter or Space, and Escape
reaches the active sheet. Native text input already routes IME preedit and
commit events to the focused field.
