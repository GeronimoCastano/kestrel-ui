# Networking

`httpRequest(app, method, url, headers, body, ...)` queues an asynchronous
request and returns its id. Poll the id with `httpStatus`, `httpText` and
`httpFree`; the result arrives as an event. `httpReceived` counts the bytes so
far, for a progress bar. The engine uses NSURLSession on Apple platforms, WinHTTP
on Windows, `HttpURLConnection` on Android and libcurl on Linux, and never blocks the
frame loop.

Advanced callers can use the C ABI functions in `kui.h` directly. The public
apps ship without a client id, secret or token, and their demos use fixture data.
Do not put a credential or real account data in a docs example or screenshot.

The Android template asks for the network permission. On phones, plain `http://` and
`ws://` addresses work only for the device itself. To reach a test server on your
computer from an Android device, run `adb reverse tcp:8080 tcp:8080` and use
`http://127.0.0.1:8080`. HTTPS uses the system trust store. Treat all
response text as untrusted input: parse it, cap its size, and show an error
state rather than crashing.
