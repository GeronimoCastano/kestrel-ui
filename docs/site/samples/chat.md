# Kestrel Chat

Kestrel Chat is an unofficial WhatsApp client. You link your own number, as you
would for WhatsApp Web, and read and write your chats in a Kestrel UI window.
You can also open a demo with invented people who answer you. The demo needs no
account and opens no connection.

!!! warning "Unofficial"
    WhatsApp and Meta did not make, endorse or review this app. WhatsApp's
    terms restrict unofficial clients, and WhatsApp can limit or ban a number
    that uses one. Do not link a number you cannot afford to lose. WhatsApp is
    a trademark of WhatsApp LLC.

Source: [apps/chat](https://github.com/GeronimoCastano/kestrel-ui/tree/main/apps/chat).

![Chat in light mode with a sent message in the demo thread](../assets/shots/chat-composed.jpg)

## Run it

With [Kestrel UI installed](../getting-started/install.md), run the app from
the repository root and choose **Try the demo**.

```sh
kestrel run apps/chat/app.kes
```

## Appearance and motion

Open **Settings → Appearance** and choose **System**, **Light** or **Dark**.
System follows the device. Chat remembers the choice separately for the demo
and your linked account. New messages slide into place when you send them.
Click a quoted reply to scroll to the original message, if it is stored locally.

## Link your number

Use the macOS bundle built with Rust, or run the desktop app from the repository
root after building the helper. On Linux you can set `CHAT_BRIDGE` to the full
path of the compiled helper. The Linux installers, Windows archive and mobile
packages do not bundle it. Use **Try the demo** to explore the interface on those
platforms. The helper needs a POSIX shell and a desktop host that can start a
child process.

1. Choose **Connect WhatsApp** and read the risks.
2. Scan the QR code from **Linked devices** on your phone, or choose **Use my
   phone number instead** and type the code the app shows you.
3. Wait while your phone sends your recent history.

**Settings** has a button that unlinks this computer and erases the chats stored
on it.

## What works

You can send text, photos, videos, files and voice messages; reply, react, edit, forward, star
and delete for everyone; search messages; pin, mute and archive chats. You see
ticks, typing and who is online. Messages you write offline wait until you are
back.

The microphone takes the send button's place while the message box is empty.
WhatsApp takes voice messages in Ogg Opus, which the app makes with `ffmpeg`. On a
Mac without `ffmpeg` the recording goes as an ordinary audio message; elsewhere
the app asks you to install it.

Calls, status posts, channels and view once messages stay on your phone.

## How it is built

The helper in `bridge/` uses the MIT licensed
[whatsapp-rust](https://github.com/oxidezap/whatsapp-rust) library. It listens
on `127.0.0.1` with a random port and token. The app starts it after you agree
to the risks, reads its events with `httpRequest` and stops it on exit. Both
keep their files in the app's data folder, under your local user account.
Chats are stored there without extra encryption.

| File | Contents |
|---|---|
| `app.kes` | The event loop and what each control does |
| `view.kes` | Every screen |
| `state.kes` | Messages, chats and what the window shows |
| `store.kes` | The SQLite database |
| `link.kes` | Requests to the helper and its events |
| `demo.kes` | The invented people and their answers |

The demo uses the same storage and screens as a linked account, in a separate
database file. Start with `state.kes`, then read `chatView` in `view.kes`.

[ZapFast](https://github.com/crmne/zapfast), another native client, showed what
a small app around this library can do.

## Building from source

The offline demo needs no helper. For WhatsApp, install Rust and run
`make app.chat.bridge` from the checkout. On macOS, `make apps.mac` builds
`build/apps/Kestrel Chat.app` and includes the helper when Rust is available.
