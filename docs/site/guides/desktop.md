# Tray icon, shortcuts and login

A player, a chat or a clipboard tool is useful while its window is closed. Three lines in the view make
an app stay, give it an icon and let a shortcut reach it from every other app.

```kestrel title="radio.kes"
--8<-- "examples/ui/system/radio.kes"
```

## Go on without a window

`ui.keepRunning()` hides the window when someone closes it. The state, the timers and the jobs go on. Call
it only while there is a reason, such as music that plays: in all other scenes, closing the window ends
the app as people expect.

The window comes back from the Dock on a Mac, from the icon beside the clock on Windows and Linux, and
from starting the app again. `raiseWindow(app)` shows it from your code.

A Linux desktop may have no place for icons. The app then ends with its window, because nobody could
find it again.

`stopRuntime(app)` ends the app. The menu of the icon has a Quit item of its own.

## Commands in the icon's menu

A command with `tray = true` stands in the menu, between Open and Quit. The menu follows the view, so
`Play` turns into `Pause`, and a command that the view leaves out is gone.

On a Mac the icon appears in the menu bar as soon as there is such a command. `ui.trayIcon("icon.png")`
chooses its picture. A black one on a transparent ground takes the colour of the menu bar.

## Shortcuts in every app

A command with `everywhere = true` runs while another app has the keyboard. Use Shift or Alt with the
key, because plain shortcuts belong to the app that people work in.

Another app may have the same shortcut. `ui.refusedShortcuts()` lists the commands that did not get
theirs, so that you can say so or offer another key. On a Wayland desktop the system asks the person
first. In a test, the second of two commands with one shortcut is refused.

## Open at login

`openAtLogin(app)` registers the app, and `openAtLogin(app, on = false)` takes it back. Offer it as a
choice. The system's settings can change it too, so ask `opensAtLogin(app)` for the current answer.

On Windows and Linux an app that calls `ui.keepRunning()` in its first scene opens as an icon, without
its window. A Mac app must be packaged first, and its window opens.

## On phones

Phones have no tray and no such shortcuts. The commands work inside the app, `ui.keepRunning()` has no
effect, and `openAtLogin` returns an `Error`.

## Test it

```kestrel
let window := testApp(Radio(), view)?
window.run("Play")?
assertEq(window.tray()?, Some(["Pause", "Choose a station"]))
window.close()?
assertTrue(window.isOpen() && !window.isVisible())
```
