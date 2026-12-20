# Kestrel Music

Kestrel Music plays your Spotify library in a Kestrel UI window. You connect it
with your own Spotify developer app, and a guide inside the app takes you
through the steps. You can also open a demo with a made-up catalogue. The demo
needs no account and opens no connection.

!!! note "Unofficial"
    Spotify did not make, endorse or review this app. Spotify is a trademark of
    Spotify AB.

Source: [apps/kmusic](https://github.com/GeronimoCastano/kestrel-ui/tree/main/apps/kmusic).

![Music in dark mode with lyrics beside the library](../assets/shots/kmusic-playing.jpg)

## Run it

From the repository root with [Kestrel UI installed](../getting-started/install.md),
run the app and choose **Try the demo**.

```sh
kestrel run apps/kmusic/app.kes
```

## Appearance and player layout

Press Cmd+, (Ctrl+, on Windows and Linux) to open **Settings**. The account
menu under your profile has it too. Choose **System**, **Light** or **Dark**
there. System follows the device. The player keeps its dark background in both
themes.

**Player** puts the player in a side panel or in a bar at the bottom, and the
app remembers the choice. The side panel needs a window at least 1,120 points
wide. The panel button above the cover and the one at the right end of the bar
switch between the two.

## Connect Spotify

You need Spotify Premium. The guide in the app walks you through this:

1. Open the [Spotify developer dashboard](https://developer.spotify.com/dashboard)
   and create an app with the Web API.
2. Add the redirect URI `http://127.0.0.1:43821/callback`.
3. Paste the app's client ID into Kestrel Music and sign in with your browser.

The app signs in with PKCE, so it never asks for a client secret. This
repository contains no client ID. Check the [Spotify developer limits](https://developer.spotify.com/documentation/web-api/concepts/quota-modes)
before sharing access. The player stores the client ID and OAuth tokens in its
local SQLite database without additional encryption. Keep that file private.
Settings and the account menu let you log out and clear the stored tokens.

The browser needs to reach the callback on the same machine. For the mobile
layout, use the demo. Live sign-in and playback have not been verified on mobile.

## Play on this computer

Open Spotify on a playback device and select it from the device menu.
For local playback on macOS without the Spotify app, install Soloist separately.
The player looks for it in the standard Homebrew paths.

```sh
brew install --cask spotify-soloist
```

Create its API key in the
[Spotify dashboard](https://developer.spotify.com/dashboard/soloist). The guide in
the app shows you where to enter it. Run this in Terminal and enter the key
when prompted.

```sh
soloist setup-api-key --data-dir "$HOME/Library/Application Support/KestrelUI/kmusic/playback/soloist"
```

Select **Kestrel Music** in Spotify’s device list to link the player.
Logging out of Kestrel Music leaves Soloist’s own credentials in its data folder.

## On a phone

Below 780 points the window becomes one column. Tabs at the bottom replace the
sidebar, and a small player sits above them. Press it to open the full player,
and press the lyrics there to fill the screen with them.

## Lyrics

The now playing panel shows the words of the song and moves with the music. The
button in its corner opens them across the window, and so does **View › Lyrics**
(Cmd+Y). Click a line to jump to it.

Spotify's Web API has no lyrics, so the app asks [LRCLIB](https://lrclib.net), an
open library that needs no account. It sends the title, artist, album and length
of the song that is playing, and only while the panel or the lyrics are on
screen. Some songs have no words there, or words without timings. The demo uses
invented words and sends nothing.

## How it is built

| File | Contents |
|---|---|
| `app.kes` | The event loop and what each control does |
| `view.kes` | Every screen |
| `state.kes` | The library, the queue and what the window shows |
| `spotify.kes` | Sign-in and the shapes of Spotify's answers |
| `api.kes` | Web API requests and what their answers change |
| `lyrics.kes` | Reading timed lyrics and finding the current line |
| `playback.kes` | Running Soloist on this computer |
| `demo.kes` | The made-up catalogue |

The demo's covers are original artwork in `assets/kmusic/fixture`. Start with
`state.kes`, then read `view.kes`.

## Building from source

On macOS, `make apps.mac` builds `build/apps/Kestrel Music.app`.
