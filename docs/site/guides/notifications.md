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

### Every week or every day

`days = 7` brings the message back every week and `days = 1` every day. `at` gives the weekday and the time of
day, which stay the same when the clocks change:

```kestrel
let monday := datetime.localZone()?.toUnix(DateTime(2027, 3, 8, 18, 30, 0))
notify(app, "Lesson", "Unit 12 is waiting.", at = monday, days = 7, key = "monday")
```

For Monday and Thursday, send two messages with a key each. Windows plans the next 60 times, so send the message
again now and then, for example in `onStart`.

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

A chat message for a closed app starts on your server and travels through Apple or Google. They give each
device an address, and your server sends the message to that address. `Push` in `kui.push` gets it:

```kestrel title="news.kes"
--8<-- "examples/ui/notify/news.kes"
```

`ask` asks the person, so call it when they press something. `open` in `onStart` asks nobody. It gets the
address again when the person agreed before, because Apple and Google change it now and then.

Send `service` and `token` to your server each time `handle` returns `true`, together with the person who is
signed in. When they sign out, call `close` and let your server forget the address. Otherwise the messages of
one person reach the next.

The system shows the message, also while your app is open, and a tap calls `onOpen` with the `link` of the
message.

| System | What it needs |
|---|---|
| iOS | A paid Apple developer account, and an App ID with Push Notifications turned on. |
| macOS | The same, and the app's provisioning profile in `MACOS_PROFILE` when you package. |
| Android | A free Firebase project. Give its file `google-services.json` in `APP_FIREBASE` when you package. The device needs Google's services. |
| Windows, Linux | Not available, and `status` is `Missing`. An open app can use [live connections](live-connections.md). |

### What your server sends

Kestrel's services example has a [`push.kes`](https://github.com/GeronimoCastano/kestrel/blob/main/examples/services/push.kes)
that sends to both companies. Copy it into your server, or send these requests yourself.

To Apple, for an address whose service is `apple`, a `POST` over HTTP/2 to
`https://api.push.apple.com/3/device/TOKEN`. For `apple-test` the server is
`https://api.sandbox.push.apple.com`. [Apple describes the
headers](https://developer.apple.com/documentation/usernotifications/sending-notification-requests-to-apns).

```json
{"aps": {"alert": {"title": "Ana", "body": "Dinner at eight?"}, "sound": "default"}, "link": "chat:12"}
```

To Google, a `POST` to `https://fcm.googleapis.com/v1/projects/PROJECT/messages:send`. [Google describes how
to sign in](https://firebase.google.com/docs/cloud-messaging/send/v1-api).

```json
{"message": {"fid": "TOKEN", "notification": {"title": "Ana", "body": "Dinner at eight?"}, "data": {"link": "chat:12"}}}
```

When Apple answers `410` or Google answers `UNREGISTERED`, the app is gone from that device. Forget the
address.

Messages can get lost or come late, and both companies can read them. Say that something is new, and let
the app read the rest from your server.

### Try it

The iPhone simulator gets a real address of Apple's test service on a Mac with Apple silicon. You can also
show a message without a server:

```sh
xcrun simctl push booted org.example.news message.json
```

## Test it

A test reads the messages instead of showing them:

```kestrel
window.click("Start")?
assertEq(window.notifications()?.map(n => n.key).toList(), ["tea"])
window.open("tea:done")?
window.wait(50.0)?
assertTrue(window.shows("Enjoy your tea."))
```

`window.push` plays Apple and Google. Without it, `ask` gets the address `pretend-device` of `apple-test`:

```kestrel
window.push("google new-address")
window.push("refused")
window.push("error:No network")
```
