# Text and fonts

`text(value, key = "", size = 0.0, fontFamily = 0, ...)` creates a text node.
`size = 0.0` inherits the surrounding default; pass points to set a size.
`fontWeight` is 100 to 900, `italic` is a Bool, and `textColor` is
`0xRRGGBBAA`. `lineHeight` is a multiple, `letterSpacing` and `wordSpacing` are
points, `textAlign` is `0` start, `1` center or `2` end.

Set `multiline = true` and a finite width to wrap. `textOverflow` and
`textEndReserve` control truncation; `whiteSpace` selects the CSS-like policy.

On macOS text has the fuller strokes of a native app. Pass
`fontSmoothing = false` to `run` for the thin strokes of a web page that sets
`-webkit-font-smoothing: antialiased`.

`textSpans` applies font, color and decoration to ranges inside one node.

Fonts are selected by the `fontFamily` slot. Zero is the UI sans, 1 the mono or
system values, and app-loaded fonts go through `kui.session.fontLoad`.
The bundled fonts Inter, JetBrains Mono, Lexend Deca and Noto are OFL; see
`assets/licenses`. The platform's system font is the fallback for scripts not
covered by a bundled font.

Load a font of your own in `run`'s `onStart`, which gets the window before the
first frame, and select it with family `100 + slot`:

```kestrel
function start(mut s : App, app : AppRef) : void or Error with Effects {
    let path := fs.resource("fonts/RobotoMono-Regular.ttf").resolve()?
    let _ := fontLoad(app, 17, path, 400, false)?
}

run("Typing", 1280, 800, App(), view, onStart = start)?
// text("hello", fontFamily = 117)
```

Use `textWidth(value, size, family)` for measurement. Put expensive shaping
outside the frame path when you can; the engine caches glyphs and text layout.

Try the [live text input example](../examples/components.md#text-input).
