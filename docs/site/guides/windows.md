# More than one window

An inspector, the settings, a note in a window of its own: `ui.window` opens another window of the app
for as long as the view calls it. Keep whether it is open in the state.

```kestrel title="window.kes"
--8<-- "examples/ui/app/window.kes"
```

The view of a window gets the same state and a `ui` of its own. A handler in one window changes the state,
and all windows draw again. Focus, text fields, menus, dialogs, `ui.after` and component state belong to
their window.

For a window per document, call `ui.window` in a loop and put the document's id in the key:

```kestrel
for (id in s.opened) {
    ui.window(f"note-{id}", titleOf(s, id), 480, 360, editor(id), move t => { t.close(id) })?
}
```

Here `editor(id)` returns the view of one note, as `move (s, mut ui) => { ... }`.

## Opening and closing

A new window opens beside the first one, and later where the person left it. `raiseWindow(app, key)` in a
handler brings a window to the front that is open behind another.

The close button runs `onClose`. The window goes when the view stops calling `ui.window`, so a handler that
changes the state closes it too. When the view of a window calls `ui.unsaved`, the app asks before that
window closes and before the app quits.

The app ends with its first window. `ui.keepRunning()` hides the first one instead, and the others stay.

## Shortcuts

A shortcut goes to the commands of the window in front. The first window's commands get the ones that it
does not have, so Command-N works everywhere. Give `everywhere` and `tray` commands to the first window.

## Phones

A phone shows one window at a time. There the same call shows a page over the scene, with its title and a
close button, so an app needs no second layout. Run the app with `KUI_ONE_WINDOW=1` to see the page on a
computer.

## Tests

`useWindow` picks the window that the test clicks and reads:

```kestrel
let mut app := testApp(Paint(), view)?
app.click("Inspect")?
app.useWindow("inspector")?
app.click("Less")?
assertEq(app.state.red, 192.0)
app.close()?
assertEq(app.windows(), [])
```
