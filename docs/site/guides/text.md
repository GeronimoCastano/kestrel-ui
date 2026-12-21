# Text and fonts

`text(value, key = "", size = 0.0, fontFamily = 0, ...)` creates a text node.
`size = 0.0` inherits the surrounding default; pass points to set a size.
`fontWeight` is 100 to 900, `italic` is a Bool, and `textColor` is
`0xRRGGBBAA`. `lineHeight` is a multiple, `letterSpacing` and `wordSpacing` are
points, `textAlign` is `0` start, `1` center or `2` end.

Text wraps at its own width or its parent's. `textOverflow` and
`textEndReserve` control truncation; `whiteSpace` selects the CSS-like policy.

One text node holds up to 1,023 bytes of UTF-8. The engine cuts a longer value
and names the node on standard error. Give each paragraph of a long document its
own `text`.

A text field has the same limit. `TextBinding` and `TextBuffer` cut a longer
starting value, so check the length before you let someone edit saved text.

On macOS text has the fuller strokes of a native app. Pass
`fontSmoothing = false` to `run` for the thin strokes of a web page that sets
`-webkit-font-smoothing: antialiased`.

`textSpans` applies font, color and decoration to ranges inside one node.

Fonts are selected by the `fontFamily` slot. Zero is the UI sans (Inter), 1 the
bundled mono (JetBrains Mono), 2 to 6 the serif, sans and platform faces, and 7
the bundled display face (Lexend Deca). App-loaded fonts go through
`kui.session.fontLoad`. The bundled fonts Inter, JetBrains Mono, Lexend Deca and
Noto are OFL; see `assets/licenses`. The platform's system font is the fallback
for scripts not covered by a bundled font.

The engine reads the bundled fonts from `assets/fonts` beside the app (or in a
macOS bundle's `Resources`), then from the kestrel-ui folder it was built from,
then from `share/kestrel-ui/assets`, where `cmake --install` puts them. A face
it cannot find is reported once on standard error, and its text draws in the
sans face.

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
