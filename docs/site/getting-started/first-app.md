# Your first app

[Install Kestrel UI](install.md) first. Follow the seven steps below or
[skip to the full counter](#7-build-and-run).

## 1. Display the count

An app calls `run` with a title, a size, a state object and a view function. The
state is a class of your own. This one holds the count.

```kestrel
import kui.app.{run, Ui}
import kui.ui.{Node, column, text}

class Counter {
    public var count : Int
    new() { this.count = 0 }
}

function view(s : Counter, mut ui : Ui[Counter]) : Node or Error =
    column(children = [text(f"Count {s.count}")])

run("Counter", 320, 180, Counter(), view)?
```

`run` opens the window, handles messages, redraws and closes the window when
the user quits. The default background is transparent, so step 2 adds a surface.

## 2. Put the content on a background

`column` lays children out from top to bottom. `fillColor` is an
`0xRRGGBBAA` integer. `ui.safeWidth` and `ui.safeHeight` reserve the room left by
the status bar and home indicator.

```kestrel
column(width = ui.safeWidth, height = ui.safeHeight,
       fillColor = 0x0C0C11FF,
       children = [text(f"Count {s.count}", textColor = 0xFFFFFFFF)])
```

## 3. Read the state in the view

`run` passes your `Counter` to `view` each time it draws. The view reads
`s.count` and returns nodes. It changes nothing: handlers do that, and `run` owns
the event loop.

## 4. Make a button

`button` takes its label, a message id, a key and optional geometry. The message
will be an integer from `ui.on` in the next step.

## 5. Register the handler with `ui.on`

`ui.on` appends an inline handler and returns its message id. The handler runs
with the mutable state, so the state change is ordinary Kestrel.

```kestrel
function view(s : Counter, mut ui : Ui[Counter]) : Node or Error {
    let increment := ui.on(t => { t.count += 1 })?
    ...
}
```

The handler list is rebuilt every scene. A message that no longer exists after a
scene cannot be dispatched to a different handler.

## 6. Center the button

Set `align = ALIGN.center` and `justify = JUSTIFY.center`. Give the button
points, not pixels: width 240, height 100, radius 50 and font size 46. The color
`0xD0FF5AFF` is opaque lime. `textColor` and `fillColor` follow the same order.

## 7. Build and run

Copy the complete file, including the updated imports.

```kestrel title="counter.kes"
--8<-- "examples/getting-started/counter.kes"
```

Save the file as `counter.kes` and run it from its folder.

```sh
kestrel run counter.kes
```

Click the button. The label changes to `Count 1`, then `Count 2`.
To create a standalone executable, use `kestrel build counter.kes`.
The [headless guide](../guides/testing.md) covers automated UI checks.

Next, [run on an iPhone and Android](iphone-and-android.md).
