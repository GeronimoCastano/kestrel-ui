# Networking

`httpRequest(app, method, url, headers, body, ...)` queues an asynchronous
request and returns its id. Poll the id with `httpStatus`, `httpText` and
`httpFree`; the result arrives as an event. `httpReceived` counts the bytes so
far, for a progress bar. The engine uses NSURLSession on Apple platforms, WinHTTP
on Windows and libcurl elsewhere, and never blocks the frame loop.

Advanced callers can use the C ABI functions in `kui.h` directly. The public
apps ship without a client id, secret or token, and their demos use fixture data.
Do not put a credential or real account data in a docs example or screenshot.

Network access is explicit in the app manifest and in permissions on iOS and
Android. A plain `http://` request is allowed only on a loopback test server
where the platform permits it. HTTPS uses the system trust store. Treat all
response text as untrusted input: parse it, cap its size, and show an error
state rather than crashing.
