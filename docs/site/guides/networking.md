# Networking

`ui.load` asks a server for something while the view needs it, and hands the answer to your state:

```kestrel title="weather.kes"
--8<-- "examples/ui/load/weather.kes"
```

- The request starts when a view first names its key. The next frames keep it, so it runs once.
- A new address or a new key asks again. "Refresh" and "Try again" change the key, as `berlin-{s.tries}` does here.
- When the view no longer names the key, because the person went to another page, the answer is dropped.
- The handler gets a `Response` with `status`, `body` and `headers`, or an Error when no server answered. The message
  of that Error is in the language of the window, so you can show it. A status such as 404 is an answer too, so
  look at `status` first.
- `json.decode` with `snakeCase = true` reads `wind_speed_10m` into the field `windSpeed10m`. See
  [std.json](https://geronimocastano.github.io/kestrel/std/json/).

`method`, `body` and `headers` send something with the request:

```kestrel
ui.load("orders", "https://shop.example/orders", move (s, reply) => s.fill(reply),
    headers = Map("Authorization" => f"Bearer {s.token}"))
```

Show a `spinner` while the answer is on its way. [Controls](controls.md#show-that-something-takes-time) has an example.
Your tests can [answer the requests themselves](testing.md#a-server-of-your-own).

## Which one to use

| You want to | Use |
| --- | --- |
| Show what a server has | `ui.load` |
| Show a picture from the web | [`image` with its address](images.md#pictures-from-the-web) |
| Send a change that must arrive, also after a time without network | [`Outbox`](offline.md) |
| Hear about changes at once, as in a chat | [A live connection](live-connections.md) |
| Download a large file, or count its bytes | `httpRequest`, below |

## Requests by hand

`httpRequest(app, method, url, headers, body, ...)` in `kui.session` queues a
request and returns its id. Poll the id with `httpStatus`, `httpText` and
`httpFree`; the result arrives as an event. `httpReceived` counts the bytes so
far, for a progress bar, and `savePath` writes the answer to a file.

## On each system

Requests use NSURLSession on Apple platforms, WinHTTP
on Windows, `HttpURLConnection` on Android and libcurl on Linux, and never block the
frame loop. HTTPS uses the certificates that the system trusts.

The Android template asks for the network permission. On phones, plain `http://` and
`ws://` addresses work only for the device itself. To reach a test server on your
computer from an Android device, run `adb reverse tcp:8080 tcp:8080` and use
`http://127.0.0.1:8080`.

Treat all response text as untrusted input: decode it into a record, and show a message
when it doesn't fit. A key or a password in an app can be read by anyone who has the app, so keep
the keys of other services on your own server.
