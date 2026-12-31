# Audio and media

`kui.session` exposes the audio service: `audioPlay`, `audioStop`,
`audioPlaying`, `audioQueued` and `audioImport` for local files. The engine
decodes WAV, MP3, FLAC and OGG Vorbis in C. Playback is asynchronous and keeps
the UI loop free. Check the returned status before assuming a file exists.

The audio service suits short sounds. For songs, podcasts and films use `Player`, below, which streams and
can play on while another app is in front. A local sample fixture in `assets/audio` is for tests; it is not
a music catalogue.

The flagship music app loads a fixture library and plays a local preview. It
does not call a music service. Use `imageAccentColor` for a cover tint, but do
not fetch a remote image just to fill a fixture.

## Play a video

`Player` in `kui.player` plays a video or a sound with the player of the system. It uses the video hardware
and streams from the web. Keep one in the state, open it in `onStart` and pass each event to `handle`:

```kestrel
--8<-- "examples/ui/player/film.kes"
```

`view` draws the picture with a play button, a position bar, the time and a mute button. The bar leaves
while the video plays and comes back when the pointer is over it or the video pauses. A click on the
picture plays or pauses, and the arrow keys move the position while the bar has the focus.

For your own look, take the parts: `picture` is the video alone, and `controls` is the bar alone. A
picture is an image, so round corners, layers and motion work on it.

```kestrel
column(gap = 8.0, children = [
    page.film.picture(320.0, 180.0, radius = 12.0),
    button(if page.film.running() then "Pause" else "Play", ui.on((mut p) => { p.film.toggle() })?),
    button("Twice as fast", ui.on((mut p) => { p.film.setRate(2.0) })?),
])
```

`film.status` says what it does, and `Failed(why)` holds the reason when it cannot play. A file goes under
`assets/`, like an image, so that a package carries it. A web address must use `https`, except on the same
computer.

| | Plays |
| --- | --- |
| Everywhere | MP4 with H.264 and AAC, and MP3 |
| macOS and iOS | also HEVC, and HLS streams (`.m3u8`) |
| Android | also HEVC, VP9 and HLS streams |
| Windows | also HEVC where its extension is installed, and HLS streams |
| Linux | what the GStreamer plugins of the computer play |

Linux needs GStreamer with its base, good and libav plugins. Most desktops have them, and the `.deb` package
of an app with a player recommends them. Without them the status says what to install.

On a phone the player falls silent while another app is in front, and goes on when yours comes back. To play
on, show the sound on the lock screen, as the next part tells.

Under `kestrel test` no player opens. The app sees a video of one minute that follows the test's clock, so
`app.wait(5000.0)?` moves it by five seconds.

## Play on behind other apps

`nowPlaying` shows the sound on the lock screen and in the media controls of the system. The keys of a
keyboard and the buttons of a headset work too. Play, pause and seek need no code in the app. With
`skips = true` there are buttons for the next and the previous sound, and the app decides what follows.
Without it there are buttons that go 15 seconds forward and back, or as many as `leap` says:

```kestrel
--8<-- "examples/ui/player/songs.kes"
```

Give it a `cover` as well, a picture file such as `assets/cover.png`. An empty title takes the sound away
from the lock screen again.

An app that calls `nowPlaying` keeps playing on a phone when the person opens another app or turns the
screen off. The packaging scripts see the call and ask iOS and Android for this, so there is nothing to set.
The next song starts there too, and the app draws nothing meanwhile. A ringing phone or another app with
sound pauses yours, and so do headphones that come out. After a call the sound goes on if it played before.

| | Where it shows |
| --- | --- |
| iOS | Lock screen, Control Center, headset |
| Android | Lock screen, quick settings, headset, watch |
| macOS | Now Playing in Control Center, media keys |
| Windows | The volume panel, media keys |
| Linux | The media controls of GNOME, KDE and other desktops that read MPRIS, media keys |

## Show the camera

`Camera` in `kui.camera` shows what the camera sees, saves photos and reads QR codes. Keep
one in the app's state and open it when the person asks for it.

```kestrel
import kui.app.{run}
import kui.camera.{Camera}
import kui.ui.{column, text}
import kui.widgets.{button}

class Door {
    public var camera : Camera = Camera(codes = true)
    public var ticket : String = ""
}

run("Door", 400, 480, Door(), (door, mut ui) => column(gap = 12.0, padding = 24.0, children = [
    door.camera.view(352.0, 264.0, radius = 12.0),
    button("Scan a ticket", ui.on((mut d, app) => { d.camera.open(app) })?),
    text(door.ticket),
]), onEvent = (mut d, app) => {
    let mine := d.camera.handle(app)
    if let Some(code) := d.camera.scanned() {
        d.ticket = code
        d.camera.close()
    }
    mine
})?
```

The first `open` makes the system ask the person. `view` shows a sentence while there is no
picture, such as when they said no; `status` tells the same to your code, and `picture` is
the live picture alone. `photo("face.jpg")` saves what it sees. `flip` changes between the front and
the back of a phone. The camera of a phone rests while another app is in front.

A code can hold anything, and anybody can print one. Check its text before you open a link
or trust it.

`qrCode` in `kui.widgets` draws a code for another device to read:

```kestrel
qrCode("https://kestrel-lang.org", size = 160.0, label = "Kestrel's website")?
```

The packaging scripts see that an app uses the camera and ask for what the systems need.
`APP_CAMERA="Scans your ticket"` replaces the sentence in the system's question; for
`macos_app.kes`, pass `--camera "Scans your ticket"`.

A test has no camera. `testApp(..)?.camera("ticket.png")` puts a picture in front of it, and
`camera("refused")` plays a person who says no.

## Record the microphone

`Recorder` in `kui.audio` writes what the microphone hears into a WAV file. The
samples go to disk as they arrive, so a long recording needs no memory.

```kestrel
import kui.app.{run}
import kui.audio.{Recorder, RecorderState}
import kui.session.{AppRef, every, dataDirectory}
import kui.ui.{column, text}
import kui.widgets.{button}

class Note {
    public var recorder : Recorder = Recorder()
    public var wanted : Bool = false
    public var recording : Bool = false
    public var saved : String = ""
    public var status : String = "Ready"
}

// The view has no effects, so the recorder is read here, ten times a second.
function follow(mut note : Note, app : AppRef) : Bool or Error with Effects {
    if note.wanted {
        note.wanted = false
        note.recorder.start(app, dataDirectory("notes")? + "note.wav", sampleRate = 16000)?
    }
    note.recording = note.recorder.state() == RecorderState.Recording
    note.status = match note.recorder.state() {
        Idle => if note.saved == "" then "Ready" else f"Saved {note.saved}",
        Asking => "Allow the microphone to start",
        Recording => f"{note.recorder.seconds():.0f} s",
        Refused => "Allow the microphone in your privacy settings",
        Failed(why) => why,
    }
    true
}

run("Note", 320, 200, Note(), (note, mut ui) => column(gap = 12.0, padding = 24.0, children = [
    text(note.status),
    if note.recording { button("Stop", ui.on((mut n) => { n.saved = n.recorder.finish()? })?) }
    else { button("Record", ui.on((mut n) => { n.wanted = true })?) },
]), onEvent = follow, onStart = (mut n, app) => { let _timer := every(app, 100.0, 0)? })?
```

The first `start` makes the system ask the person, and the recording begins when they
agree. `recorder.level()` gives the loudest sound since the last call, for a meter, and
`recorder.cancel()` deletes the file.

Say why the app records when you package it. `APP_MICROPHONE="Records your notes"` puts
that sentence in the system's question on macOS and iOS and asks for the permission on
Android; for `macos_app.kes`, pass `--microphone "Records your notes"`. macOS closes a
packaged app that opens the microphone without a reason.

Under `kestrel test` no microphone opens. The file holds silence for as long as the test
waited, so a test can check the whole flow.

## Read a text aloud

`kui.speech` reads with the voices of the person's device:

```kestrel
import kui.speech as speech

button("Listen", ui.on(move (mut s, app) => { speech.say(app, s.word, language = "ru")? })?)
```

`rate = 0.5` reads slowly, and the next text takes the place of the one before. Not every device has a voice for every
language: `speech.hasVoice(app, "ru")` tells you, and people add voices in the settings of their system. Linux needs Speech
Dispatcher. In a test `window.said()` lists the texts, and nothing makes a sound.
