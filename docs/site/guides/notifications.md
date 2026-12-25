# Notifications

`notify` shows a message outside your app, now or at a time you choose.

```kestrel title="tea.kes"
--8<-- "examples/ui/notify/tea.kes"
```

A handler gets the app as its second argument, which `notify` needs. The first message asks the
person for permission on macOS, iOS and Android, so send it after they press something that explains
why.

## Taps

When someone taps the message, your app comes forward and `onOpen` receives the `link` you gave. The
same happens when the app was closed and the tap starts it. The link can be any text, such as
`note:12`. It needs no entry in the package.

## Later messages

`at` is a Unix time in seconds. For a time on someone's clock, `std.datetime` knows the zone:

```kestrel
let at := datetime.localZone()?.toUnix(DateTime(2027, 3, 8, 9, 0, 0))
```

The system keeps the message, so it shows when your app is closed and after a restart of the device.
Android may move it by some minutes to save power.

Linux desktops have no such service. There the message shows only while your app is open. Send it again
in `onStart` with the same `key`: it replaces the one that waits, on every system.

## Change or take back

The next message with the same `key` takes the place of the last one, whether it still waits or is
already on screen. `cancelNotification(app, "tea")` takes it back. Give each reminder a key of its own,
such as `note-12`.

## What each system needs

| System | What it needs |
|---|---|
| macOS | The [packaged app](../reference/packaging.md#package-one-app). A program started from a terminal cannot send any. |
| iOS | Nothing more. |
| Android | Nothing more. The package asks for the permission. |
| Windows | Windows 10 or later. Give `APP_ICON` when you package, and the message shows your icon. |
| Linux | A desktop with a notification service, which GNOME, KDE and most others have. |

`notify` returns `false` when the system shows nothing. Someone can turn your notifications off at any
time, so keep the information in the app too.

## Messages from your server

A message that starts on your server, such as a chat message for a closed app, goes through Apple or
Google. Kestrel UI does not include that yet.

## Test it

A test reads the messages instead of showing them:

```kestrel
window.click("Start")?
assertEq(window.notifications()?.map(n => n.key).toList(), ["tea"])
window.open("tea:done")?
window.wait(50.0)?
assertTrue(window.shows("Enjoy your tea."))
```
