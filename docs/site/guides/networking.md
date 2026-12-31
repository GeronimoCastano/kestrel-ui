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

## A server with its own certificate

A computer at home or a device on the local network has no certificate that a system trusts. Let it
make one, and give the app its SHA-256 over a path that nobody can change, such as a QR code on that
computer's screen:

```kestrel
ui.load("status", "https://192.168.1.20:8443/status", move (s, reply) => s.show(reply), certificate = s.fingerprint)
```

That certificate will do then, also when it is self-signed or made for another name, and no other
will. A server that shows another one gets nothing: the request fails before the address, the headers or
the body leave. A plain `http` address and a text that is not a SHA-256 fail too. `httpRequest` takes the
same argument, and so does `Live` for [live connections](live-connections.md).

`openssl x509 -in cert.pem -noout -fingerprint -sha256` prints the value. When the server gets a new
certificate, the app needs the new value, so this doesn't suit a public website.

On Linux a request needs libcurl 7.80 or later for this. With an older one it fails.

## On each system

Requests use NSURLSession on Apple platforms, WinHTTP
on Windows, `HttpURLConnection` on Android and libcurl on Linux, and never block the
frame loop. HTTPS uses the certificates that the system trusts, unless you name one.

The Android template asks for the network permission. On phones, plain `http://` and
`ws://` addresses work only for the device itself. To reach a test server on your
computer from an Android device, run `adb reverse tcp:8080 tcp:8080` and use
`http://127.0.0.1:8080`.

Treat all response text as untrusted input: decode it into a record, and show a message
when it doesn't fit. A key or a password in an app can be read by anyone who has the app, so keep
the keys of other services on your own server.
