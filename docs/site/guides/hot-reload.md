# Hot reload in development

`make dev` rebuilds your app on each save and replaces its window with the new build. The new window opens where the old one was, at the same size, and the state the app keeps carries over. Use it to change a view or a model without losing your place.

This is for development only. `kestrel build` and `kestrel run` do not change, and an app you ship never reads saved state.

## Run it

```
make dev APP=docs/site/examples/getting-started/counter.kes
```

Two things must be in place first:

- The engine is built. Run `make engine` once, and again after you change the engine.
- `KESTREL_BIN` names a Kestrel compiler that accepts `--hot`, which is 0.10.0 or later. With an older one the terminal says so, and no window opens.

Leave the command running. Each save rebuilds the app. Ctrl-C ends the session.

## What a save does

1. The tool waits for a short quiet period after the last save, then runs `kestrel build --hot` on the app.
2. If the build fails, the compiler's error prints in the terminal. The running window keeps running, and the next good save replaces it.
3. If the build succeeds, the running window stops. Before it exits, it writes its state and its position to a private folder. The new window starts from them.

The old window stays on screen until the new build is ready.

## What carries over

- The fields of the state class you pass to `run`, including the fields it inherits from a base class. A field keeps its value when the new program has a field with the same name and type.
- A state class may refer to its own type, such as a child with an optional parent. The save writes the whole value, and the restore reads it back.
- Adding a field keeps the others. Removing a field drops only that field. Changing the code that draws the view keeps the state.
- The window's position and size. The window opens at its old place if a display still contains it.

## What does not carry over

- Fields whose type has no JSON form: functions, `Arena` and `ArenaRef` values, database connections and similar values. They start at their initial value, and the terminal names them.
- Focus, scroll positions, pointer and keyboard state, text selection, and animations in progress. Input is not replayed.

## What the terminal says

A field that does not carry over is named when the new window starts:

```
kestrel hot: not carried over: `count` (its saved value does not fit its type).
kestrel hot: not carried over: `label` (not in the saved state).
kestrel hot: not carried over: `step` (its type has no JSON form: a function value).
```

A field you removed is dropped from the saved state without a message. If the saved state cannot be read at all, the terminal says so, and the state starts fresh.

After each save, the terminal prints the time from the save to the first frame the new window draws:

```
dev: save to first frame 1.87 s (build 1.34 s, stop 0.04 s, start to first frame 0.29 s)
```

The first figure includes the wait after the save, the build, the stop of the old window and the start of the new one. In one run on macOS, the counter example took about 1.9 s per save, and the tempo app about 2.3 s. Most of that time is the build.

## Stopping

Ctrl-C ends the session, and so does closing the window. When the window stops, the app writes its state first, and then the tool deletes the private folder. If the app exits on its own with an error, the terminal prints the exit status, and the next good save starts the app again.

## Where the state lives

The tool keeps the saved state and the window's position in a new folder under the system temporary directory. Only your user can open that folder (mode 0700), and the files inside are 0600. The tool deletes the folder when the session ends. The state can hold your app's data, so keep the folder out of the project.

## Limits

- Only top-level `run(...)` calls are rewritten. The state is the argument named `state`, or the fourth argument when none is named, and it must be a class value.
- A change to any `.kes` module the app imports, directly or through another, triggers a rebuild.
- Tested on macOS only. Linux and Windows are not finished.

## Related

- [Live preview in VS Code](live-preview.md) runs the app in a panel in the editor. It replays your clicks and typing after each save.
- [Testing headless](testing.md) runs an app without a window.
