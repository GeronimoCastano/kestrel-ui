# Files, links and unsaved work

Desktop apps open files from the Finder or Explorer, answer their own links and
ask before they close over unsaved work. This guide covers the arguments and
functions for each. The editor at the end uses them together.

## Ask before closing

Call `ui.unsaved` in your view while there is something to lose:

```kestrel
if d.edited() { ui.unsaved((mut t, app) => t.save(app), name = d.path) }
```

When someone closes the window or quits, the app asks whether to save. **Save**
runs your function. Return `true` once the work is stored, and the app closes.
Return `false` to stay open, for example after someone cancels the file dialog.
**Don't Save** closes and **Cancel** goes back. On a Mac the red button shows a
dot while there are changes.

A view that stops calling `ui.unsaved` closes without a question. iPhone and
Android do not ask, because the system can end an app at any time. Save there as
people type.

## Choose files

`openFile` and `saveFile` in `kui.dialogs` show the system's dialogs and return a
path. An empty string means that the person cancelled:

```kestrel
let path := openFile(app, ["txt", "md"])?
let target := saveFile(app, "Untitled.txt", ["txt"])?
```

Phones have no such dialogs, and both return an empty string there. `ui.files` opens a file on every system,
and `ui.saveFile` saves one where the person wants it. The guide [Photos, files, location, unlocking and sharing](system.md)
shows both.

## The window comes back where it was

An app that runs with `mode = WINDOW_RESIZABLE` opens at the size and place where
people left it, maximized if it was. If that display is gone, the window opens at
the size you pass to `run`. You write no code for this.

## Open links and files

Tell the packaging script which links and files belong to your app:

```sh
APP_SCHEMES=counter APP_FILE_TYPES="tally" \
    tools/package/app.sh macos main.kes counter com.example.counter .
```

Then take them in `onOpen`:

```kestrel
run("Counter", 320, 180, Counter(), view,
    onOpen = (mut c, app, what) => { c.open(what)? })?
```

`what` is a whole link such as `counter://add?by=2`, or the full path of a file.
The function runs for the link that started the app, for later ones while it
runs, and for files dropped on the window outside a drop target.

Anyone can put a link to your app on a web page. Check what a link asks for, and
ask the person before you delete, send or pay for anything.

| Platform | Links | Files |
|---|---|---|
| macOS | the app's `Info.plist` | the app's `Info.plist` |
| Windows | the installer registers them | the installer registers them |
| Linux | the `.deb` registers them | the `.deb` registers them |
| iOS, Android | the app's own manifest | not supported |

The Windows `.zip` and the Linux `.tar.gz` register nothing, because nobody
installs them. An error from `onOpen` ends the app, so handle a file that you
cannot read.

## One copy at a time

An app with links or file types runs once. A second launch hands its link or file
to the running copy, brings that window forward and ends. For an app without
either, set `APP_SINGLE_INSTANCE=1` when you package it. Two people signed in to
the same computer each get a copy of their own.

A development build has no package information, so it starts again each time.
Pass a link or a path to it as an argument to try `onOpen`:

```sh
./build/counter "counter://add?by=2"
```

## A small editor

```kestrel
--8<-- "examples/documents/editor.kes"
```
