# Live preview in VS Code

Open a saved `.kes` app and run **Kestrel UI: Open Preview** from the Command
Palette, or click its preview button in the editor title. The preview panel
opens beside the code.

![Kestrel UI preview panel showing the button example inside a dark device frame](../assets/shots/live-preview.png)

Click in the preview to send a pointer event to the app. Typing sends printable
characters and Backspace, Delete, arrows, Home, End, Enter and Escape. **Reset**
clears the recorded input and starts the app from its initial state.

Saving the file keeps the preview responsive while the new build compiles: the
panel first replays the input log into the last good build, then replaces the
frame when the new build succeeds. A compile error appears above the hint line
and leaves the last good frame in place.

Toggle **Inspect** to highlight semantic nodes on hover. Clicking a highlighted
node jumps to its key or label in the source. This lookup searches the current
file for `key = "..."` first, then a quoted label or text, and shows a message
when no matching source text is found.

## How this preview works

This is a replay-based preview, not a streaming engine host. Each click or
typing event appends to an input log. The extension runs the app headless with
that log and displays the final frame of a 30-frame, 33 ms capture at scale 1.

For the small button example, click-to-frame replay averaged 172 ms over five
runs. A save-triggered rebuild took about 2.6 seconds. Continuous animation and
effect state that cannot be replayed are not yet part of the preview.

**Kestrel UI: Open in Native Window** is the alternative when you want the real
native window. It builds the same executable as `kestrel build` and opens it
detached.
