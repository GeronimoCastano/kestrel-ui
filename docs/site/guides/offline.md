# Working offline

A phone loses its network in a lift, and a laptop sleeps in the middle of a request. An app that
saves on the device first keeps working. `kui.outbox` holds the changes that the server has not
taken yet and sends them when it can.

```kestrel title="notes.kes"
--8<-- "examples/ui/outbox/notes.kes"
```

The outbox is a table in the app's own database, so a change survives a crash or a restart. `Outbox`
goes in the app's state and needs two calls:

- `open` in `onStart` begins to send, also what is left from the last run.
- `handle` in `onEvent` returns `true` when something changed.

`add` stores a change and returns at once. Its `save` function changes the app's own tables in the same
transaction: either both are stored or neither is.

## What the person sees

`waiting` counts the changes that have not arrived, and `problem` has a sentence that says why. The app
goes on after a pause, first of a second and then up to a minute. `sendNow` skips the pause.

A server can also say no, for example with status 422. That change moves to `refused` with the server's
answer in its `problem`, and the next one leaves. Show it, and call `again` or `forget`.

After status 401 nothing leaves until `open` runs with new headers:

```kestrel
s.outbox.open(app, headers = s.account.headers())?
```

## The server

A network can fail after the server has done the work and before the answer arrives. The app then sends
the change a second time. Each change carries a name in the header `Idempotency-Key`, the same at every
attempt. Store it, and a repeated change does nothing:

```kestrel title="server.kes"
--8<-- "examples/ui/outbox/server.kes"
```

Answer 201 for the repeated change too. The app only wants to know that the server has it.

## The answer

`delivered` is the change that the server took with the last event, and `reply` is what it answered. Use
them when the server decides something, such as the number of an order:

```kestrel
if let Some(change) := s.outbox.delivered { s.confirm(change.key, s.outbox.reply)? }
```

## Two devices

The outbox sends changes. It doesn't bring the changes of other devices: ask the server for them, or let
it tell you over a [live connection](live-connections.md). When two people change the same thing, the
server decides. Send what the person did, such as "add 2 to the basket", instead of the new total, and
most conflicts disappear.

## Test it

A test that sets `KUI_HEADLESS` stays offline unless it also sets `KUI_HTTP_LIVE=1`. `make test.outbox`
runs an app against a server that is busy, refuses changes and loses its answers.
