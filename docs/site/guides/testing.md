# Testing

`kui.testing` runs your app inside `kestrel test`, without a window. A test clicks,
types and waits, then reads your state and what is on screen:

```kestrel
import kui.keyboard.{Key}
import kui.testing.{testApp}
import std.test.{assertEq, assertTrue}
import tasks.{Tasks, view, onEvent}

@test
function savesATask() : void or Error with Effects {
    let mut app := testApp(Tasks(), view, onEvent = onEvent)?
    app.click("New task")?
    app.type("Buy milk")?
    app.press(Key.Enter)?
    assertTrue(app.shows("Buy milk"))
    assertEq(app.state.tasks.length(), 1)
}
```

The app needs four files:

| File | What it holds |
| --- | --- |
| `tasks.kes` | `Tasks`, `view` and `onEvent`, so a test can import them. |
| `main.kes` | The call of `run`. |
| `kestrel.project` | The line `package tasks`. |
| `tests/tasks.kes` | This test. |

`kestrel test` runs every test in the folder, and `kestrel test tests/tasks.kes` those of one file.

An app that uses `runMessages` opens with `testMessages`, which also takes its
`update`.

| Call | What it does |
| --- | --- |
| `click(name)` | Clicks the middle of a control; `clicks = 2` double-clicks. |
| `type(text)` | Types into the field that has the focus. |
| `press(key)` | Presses a key. `primary = true` holds Command on a Mac and Control elsewhere. |
| `hover(name)`, `rightClick(name)` | Moves the pointer there, or presses the right button. |
| `drag(name, right, down)` | Presses, moves by that many points and lets go. `rest = 500.0` waits there first. |
| `back()` | Goes back, as the Back key of Android does. |
| `longPress(name)` | Rests a finger there until it counts as a long press, and lets go. |
| `swipe(name, right, down)` | Slides a finger that far, as on a phone. `flick = true` lets a list glide on, and `hold = true` rests first, as to pick up a row. |
| `scroll(name, down)` | Turns the wheel over a list, in points. |
| `wait(milliseconds)` | Lets timers, animations and background jobs run, and brings the answers of `server`. |
| `find(name)`, `all()`, `shows(text)` | Read what is on screen. |
| `snapshot(path)` | Writes the last frame as a PNG. |

A name matches a node's `key`, or else the label or text a person sees. The label above a field means
the field. When a name fits several things, the error lists their keys. A click behaves
as a person's would: on a control that is disabled, covered or scrolled out of view it
gives an Error, and a name nobody can find lists what is on screen.

`app.safeArea(top = 59.0, bottom = 34.0)` gives the window the edges of a phone, for the clock and the home bar.

Time passes only in `wait` and with each action, 16 ms a frame, so a test gives the same
result on a slow machine. No request reaches the network. Each test runs in a process of its own and
starts with nothing stored: its preferences, secrets, database and files are separate from those of the app on
your computer, also when the test opens the database before `testApp`.

## A server of your own

`server` answers what the app asks the network. It takes a `Request` and gives a `Response`, as a handler of
`http.serve` does, so a test can hand it the handler of your real server:

```kestrel
@test
function showsTheWeather() : void or Error with Effects {
    let mut app := testApp(Weather(), view, server = _q =>
        Response(200, "{\"current\":{\"temperature_2m\":9.4,\"wind_speed_10m\":12.0}}"))?
    assertTrue(app.shows("Looking outside…"))
    app.wait(16.0)?
    assertTrue(app.shows("9.4 °C"))
    assertEq(app.requests.at(0).header("Host"), Some("api.open-meteo.com"))
}
```

The answer comes with the next `wait`, a click or a key, so a test can look at the screen before it.
`app.requests` lists what the app sent. Without a `server`, or when it gives an Error, the app hears that
nobody answered.

A server that remembers something changes a name from outside, so it starts with `move`:

```kestrel
let mut online := false
let mut app := testApp(Weather(), view, server = move _q => {
    if online { return Response(200, FORECAST) }
    online = true
    Error("offline")
})?
app.wait(16.0)?
app.click("Refresh")?
```

`ui.load`, `Outbox`, sign-in and `httpRequest` all go through it. So does an `image` with an address: answer it with
the path of a picture file, as in `Response(200, "tests/face.png")`.

## Scripts and frames

The engine also runs a whole program without a window when `KUI_HEADLESS=1`. Use this for
pictures, and for raw input that `kui.testing` has no call for. Deterministic frames
need a fixed `KUI_FRAME_MS`; `KUI_FRAMES` stops the loop after that many frames.
`KUI_SNAPSHOT` writes the last frame as PNG and `KUI_TREE` dumps the semantic
and accessibility tree as JSON.

`KUI_SCRIPT` reads JSON lines. A click by element key looks like:

```json
{"type":"click","target":"add"}
{"type":"wait","frames":4}
```

For keyboard tests, `key` is the logical value and `scancode` is the optional
physical SDL position. Set `repeat` to 1 to simulate a held key. Both optional
fields default to zero. This sequence presses, repeats and releases Ñ at
the physical US semicolon position.

```json
{"type":"key","key":241,"scancode":51}
{"type":"key","key":241,"scancode":51,"repeat":1}
{"type":"key_up","key":241,"scancode":51}
```

A headless app shows no system dialog. Answer the next alert or menu with the
label of the button you want. Without an answer, the alert closes as if someone
dismissed it:

```json
{"type":"menu","choose":"Install Update"}
```

`KUI_SNAPSHOT_DIR` plus `KUI_SNAPSHOT_FROM` writes one PNG per frame. Use
`KUI_SCALE=2` for docs clips. Compare a committed image by hash or PSNR.

`KUI_LIVE=3` with `KUI_HEADLESS=1` keeps the app running without a window. It
reads the same JSON lines from standard input as they arrive, and writes frames
to file descriptor 3: one JSON line with the size, the cursor and the changed
rectangles, then the RGBA bytes of those rectangles. Answer each frame with
`{"type":"ack"}`. The VS Code preview runs this way.

The engine tests use CTest. Framework tests run through `make test.kui`.
The `docs/site/examples/` directory is the source of truth for docs examples;
CI compiles every `.kes` file and re-renders clips in check mode. A headless
frame is evidence, not a substitute for a GPU test on a real window.

`make docs.examples` compiles every `.kes` under `docs/site/examples/` and
re-renders the clips under `docs/site/examples/ui/`, failing when a committed
clip is stale. It also builds each code block in a page that imports KUI and
calls `run`. It lists the other blocks as fragments and does not compile them, so
print a complete program when you show how to call a function.

## Routed input and interactive profiling

Use the matching Kestrel compiler with task readiness and copyable list indexing.
An app that only registers message handlers keeps its existing dispatch order. Register
a listener with `ui.events.on("canvas", Kind.PointerDown, handler)` during the view
to opt into routed delivery. Use the same key on the node. An empty key denotes
the window. For a button use `ui.events.action("save", save)` as its message and
`"save"` as its key. The listener list is rebuilt each scene.

Any keyed node can take listeners, including a plain `box` with no role or message.
The target is the topmost painted element under the pointer, or its nearest keyed
ancestor. A click goes to the nearest element that contains both the press and
the release. Suppressing the press also suppresses its click, which differs from a browser.

Capture handlers run from the window down to the target, followed by the target
and then bubbling ancestors. Focus, blur, pointer enter and pointer leave do not
bubble. Enter and leave reach only the elements the pointer crossed, so moving onto
a child does not leave its parent. A focused element that a scene removes still
receives its blur. A captured pointer keeps its routed target, while `event.hit` identifies
the key under the pointer. Call `event.capturePointer()` in a keyed handler.
Release is automatic on pointer up, cancellation and window blur.
`event.preventDefault()` suppresses pending keyboard actions, focus changes from
a press, scrolling, text editing for the current event and message activation.
A later text or IME event is a separate dispatch. A key that never reaches
the operating system cannot be recovered through routing.

To inspect a local build, run these from the source directory.

```sh
python3 tools/inspect_app.py --match save build/counter
python3 tools/inspect_app.py --compare 100 build/counter
```

The inspector shows the element bounds, listener trace, view and draw time,
layout time within drawing and cumulative renderer allocations. Each component
shows whether its builder ran and how many top-level nodes it returned. Trace
output includes key positions and visible text. Use synthetic data for recordings.
The comparison launches the executable twice in headless mode, first with memoization
disabled and then enabled. Both discard five warm-up frames. Supply the same
`KUI_SCRIPT` to replay the same inputs. Measure audio latency separately.

## Component and worker lifetime

Declare a pure subtree with `ui.components.memo`. Publish named input values
with `ui.components.inputs.set` and read each dependency through the builder's
`inputs.read`. Only the values read by the last build are compared. Ordinary
captured state is invisible to this check. Keep animation calls, event registrations
and message IDs outside the cached subtree. Nodes still pass through native layout
and painting. `ui.components.state` retains a local string while its key is present.
Handlers read it with `event.state` and replace it with `event.setState`. A value
used inside a memoized subtree must also be published as an input. Use `retain`
each scene for a cleanup callback that runs on removal or shutdown.

Declare `ui.jobs.request` each scene that needs a worker. Pass a unique key,
a revision, an immutable string snapshot, a worker and a result handler.
Jobs run serially off the window thread. Increment the revision whenever
input changes. Removing the request or changing its revision requests
cooperative cancellation and drops stale results. Use `isCancelled()` inside
long loops. The worker must leave UI and native window data on the window
thread. Return a string and percent complete. The handler runs on the window
thread and can request the next step by updating state and revision.
The optional debounce delay is in milliseconds. Blocking native calls can
delay cancellation and shutdown.
