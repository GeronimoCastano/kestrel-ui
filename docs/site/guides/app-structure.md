# App structure

An app is a state class, a view function and a message loop. `kui.app.run`
owns the window and the per-frame event loop.

```kestrel
public function run[S](title : String, width : Int, height : Int,
    mut state : S, view : (state : S, mut ui : Ui[S]) -> Node or Error,
    barColor : Int = 0, textColor : Int = 0xFFFFFFFF) : void or Error with Effects
```

The flow is one way. A pointer or key event selects a message id. The handler
registered by `ui.on` changes state. `view` builds a new tree, the engine diffs
it against the retained tree and paints the changed parts.

- `Ui.on` registers a handler for the current scene and returns a message id.
- `Ui.animate` eases a number toward a new target over milliseconds.
- `ui.width`, `height`, `safeWidth`, `safeHeight`, `safeTop` and `safeBottom`
  describe the current window in points.
- `ui.now` is the scene time in milliseconds.
- Use a plain state class for owned state. Do not put handlers in it.

The low-level loop (`beginSession`, `beginFrame`, `render`, `poll`, `endFrame`,
`destroy`) is available through `kui.session` for the advanced case.
Prefer `run`.
