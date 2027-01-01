# Live connections

A request gets one answer. In a chat, a game or a shared document, the server has news at any
time, so the connection stays open. `kui.live` holds one. The other side is `http.serve` of
Kestrel with its `live` argument, or any server that speaks WebSocket.

```kestrel title="room.kes"
--8<-- "examples/ui/live/room.kes"
```

`Live` goes in the app's state and needs two calls:

- `open` in `onStart` connects in the background.
- `handle` in `onEvent` returns `true` when something changed. `messages` then holds what has
  just arrived.

`send` works in any handler and returns at once. It returns `false` while there is no
connection, so keep the text then.

The server for this example is the chat room in the
[`std.http` reference](https://geronimocastano.github.io/kestrel/std/http/#live-connections).

## Structured messages

Messages are text. Send a record as JSON:

```kestrel
record Move(player : Int, x : double, y : double)

let _ := s.line.send(json.encode(Move(1, 40.0, 80.0)))
```

Read it with `json.decode` in `onEvent`. Treat a message that does not decode as a problem of
the server, and do not stop the app for it.

Take the list out first when the loop changes the state:

```kestrel
let news := s.line.messages
for (message in news) {
    let move : Move := json.decode(message)?
    s.place(move)
}
```

## Games

Let the server decide what happened, and let the apps send only what a player wants to do. An
app that sends its own score can send any score. Send positions about 20 times a second, and
animate between them with `kui.motion`. Everyone in a room hears the messages in the same order.

## Lost connections

A phone changes networks and a server restarts. `Live` tries again after a second, and then
waits longer each time, up to 30 seconds. `status` is `Connecting` meanwhile and `problem`
has a sentence to show.

Nobody repeats the messages that the app missed. `connections` grows with each new
connection. Ask the server for what is new when it changes:

```kestrel
if s.line.connections != s.seen {
    s.seen = s.line.connections
    let _ := s.line.send(json.encode(Since(s.newest)))
}
```

`Live` does not try again after a refusal such as status 401 or a close with a reason. `code`
and `problem` say why.

## In the background

iOS stops an app some seconds after the person leaves it, and a `Live` connection ends with it. That saves the battery: an app
that stays connected all day, for example by playing silence, keeps the radio and the processor awake. Connect again when the
window gets the focus, and ask the server what was missed. For news that cannot wait, let the server send a
[push notification](notifications.md). An app that plays sound goes on in the background while it plays.

## A server with its own certificate

Name the certificate of a computer at home when you make the connection:

```kestrel
Live("wss://192.168.1.20:8443/room", certificate = fingerprint)
```

Only a server with that certificate hears from the app. With another one `code` is 1015, `status` is
`Closed`, and the headers never leave. [Requests](networking.md#a-server-with-its-own-certificate) take the
same argument, and that page says where the value comes from.

## Signed-in people

Pass the header of `kui.signin`, and let the server check it before it sends anything:

```kestrel
s.line.open(app, headers = s.account.headers())?
```

## Several people in one document

A first version can lock the paragraph that someone edits: the server keeps the owner of each
paragraph and tells everyone. To merge edits that two people make at the same moment, use an
existing library such as [Yrs](https://github.com/y-crdt/y-crdt). It took years to get right.

## Test it

A test that sets `KUI_HEADLESS` stays offline unless it also sets `KUI_HTTP_LIVE=1`.
`make test.live` runs an app against a pretend server that breaks the connection.
