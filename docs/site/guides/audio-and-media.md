# Audio and media

`kui.session` exposes the audio service: `audioPlay`, `audioStop`,
`audioPlaying`, `audioQueued` and `audioImport` for local files. The engine
decodes WAV, MP3, FLAC and OGG Vorbis in C. Playback is asynchronous and keeps
the UI loop free. Check the returned status before assuming a file exists.

For a media-heavy app, let the platform play audio in the background only when
its manifest says so. On iOS this means the audio background mode; on Android
a foreground service. Those capabilities are app decisions, not framework
defaults. A local sample fixture in `assets/audio` is for tests; it is not a
music catalogue.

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

On a phone the player falls silent while another app is in front, and goes on when yours comes back.

Under `kestrel test` no player opens. The app sees a video of one minute that follows the test's clock, so
`app.wait(5000.0)?` moves it by five seconds.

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
        Recording => f"{note.recorder.seconds().round()} s",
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
