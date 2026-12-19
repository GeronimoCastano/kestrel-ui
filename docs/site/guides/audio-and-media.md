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
