# App structure

An app is a state class, a view function and a message loop. `kui.app.run`
owns the window and the per-frame event loop.

```kestrel
run("Counter", 320, 180, Counter(), view, onStart = start, onEvent = handle)?
```

`onStart` runs once before the first frame, `onEvent` sees each event before the
controls do, and `onFrame` runs before each view while something moves. The
[reference of `run`](../reference/kui/app.md) lists every argument.

The flow is one way. A pointer or key event selects a message id. The handler
registered by `ui.on` changes state. `view` builds a new tree, the engine diffs
it against the retained tree and paints the changed parts.

- `Ui.on` registers a handler for the current scene and returns a message id.
- `Ui.animate` eases a number toward a new target over milliseconds.
- `ui.width`, `height`, `safeWidth`, `safeHeight`, `safeTop` and `safeBottom`
  describe the current window in points.
- `ui.now` is the scene time in milliseconds.
- Use a plain state class for owned state. Do not put handlers in it.

## Messages as an enum

Once an app has more than a few controls, name what a click can mean in an enum
and start the app with `runMessages`. The view gets a third argument, `send`,
which turns a message into the id that a control takes. `update` receives the
message back.

```kestrel title="inbox.kes"
--8<-- "examples/ui/messages/inbox.kes"
```

- A message carries its own data, so `Open("Ada")` still opens Ada after the list
  has changed order.
- If you add a message and forget it in `update`, the compiler stops with
  `E_MATCH_EXHAUSTIVE`.
- Build rows with a list comprehension, `[person(name, send) for name in s.names]`.
  `list.map` refuses a function that changes what it captured, and `send` records
  each message.
- `ui.on` works beside `send` for a handler that belongs to one control.

An app that owns its event loop keeps an `Actions[Msg]` from `kui.actions`: call
`beginScene` and `endScene` around the view, `id(message)` for a control, and
`resolve(eventMsg(app))` when a control is activated. Menu commands outlive a
scene, so give them `keep(message)`. These ids are odd: use an even number for a
message you pass elsewhere, such as the `msg` of `httpRequest`. Kestrel Chat and
Kestrel Music under `apps/` both work this way.

The low-level loop (`beginSession`, `beginFrame`, `render`, `poll`, `endFrame`,
`destroy`) is available through `kui.session` for the advanced case.
Prefer `run`.
