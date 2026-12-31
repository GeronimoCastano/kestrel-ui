# Text and fonts

`text(value, key = "", size = 0.0, fontFamily = 0, ...)` creates a text node.
`size = 0.0` inherits the surrounding default; pass points to set a size.
`fontWeight` is 100 to 900, `italic` is a Bool, and `textColor` is
`0xRRGGBBAA`. `lineHeight` is a multiple, `letterSpacing` and `wordSpacing` are
points, `textAlign` is `0` start, `1` center or `2` end.

Text wraps at its own width or its parent's. `textOverflow` and
`textEndReserve` control truncation; `whiteSpace` selects the CSS-like policy.

A text or a text field holds a text of any length. After an edit the engine lays
out the paragraph that changed and draws the lines on screen. For a long
document that people only read, one `text` per paragraph still costs less memory.
Pass `maxBytes` to `TextBuffer` to limit what someone can type.

`selectable = true` lets people select a text and copy it, with a mouse, the keyboard or a finger. The guide
[Controls](controls.md#menus) shows the menu that comes with it.

A field shows its caret. When its text does not fit, the mouse wheel and the
trackpad scroll it.

On macOS text has the fuller strokes of a native app. Pass
`fontSmoothing = false` to `run` for the thin strokes of a web page that sets
`-webkit-font-smoothing: antialiased`.

`textSpans` applies font, color and decoration to ranges inside one node. A span
with a `message` is a link: a click, a tap and the Return key run its handler, the
Tab key reaches it, and a screen reader names it.

## Markdown

`markdown` shows a text with headings, lists, tasks, tables, quotes, links and code.
It suits notes, help pages, messages and the answers of an AI model.

```kestrel
import kui.markdown.{markdown}

scroll(key = "page", height = ui.height, padding = 24.0, children = [markdown(ui, "note", s.text)?])
```

A text from a stranger is safe: HTML shows as text, and an address that would run a
script opens nothing. A press on a link opens it in the browser. Give `onLink` to
open a page of your app:

```kestrel
markdown(ui, "help", s.page, onLink = move (notes, app, url) => {
    if url.endsWith(".md") { notes.open(url)? } else { let _ := openUrl(app, url) }
})?
```

`picture` gives the file of a picture. For a text of more than a few pages, keep
`parse(text)` from `std.markdown` in your state and pass the blocks.

`formulas = true` draws the TeX between dollar signs, and `highlight` colours code:

```kestrel
markdown(ui, "note", s.text, formulas = true, highlight = move (language, code) => coloured(language, code))?
```

The parts have the sizes and distances of a page to read. A chat wants less room, and tables that are as
wide as their cells. `form` says so:

```kestrel
markdown(ui, "note", s.text, form = MarkdownLook(gap = 0.6, lineHeight = 1.3, fitTables = true, codeBar = true))?
```

## Formulas

`math` draws one formula. It stands on the line of the text beside it in a row with `ALIGN.baseline`:

```kestrel
import kui.math.{math}

row(align = ALIGN.baseline, gap = 6.0, children = [text("The area is"), math("\\pi r^2"), text(".")])
math("\\sum_{n=1}^{\\infty} \\frac{1}{n^2} = \\frac{\\pi^2}{6}", size = 24.0, display = true)
```

The letters are those of New Computer Modern, the font of LaTeX. Another OpenType font for
mathematics, such as STIX Two Math or Libertinus Math, goes into a slot with `fontLoad`:

```kestrel
fontLoad(app, 18, "fonts/STIXTwoMath.otf")                     // in onStart
math("e^{i\\pi} + 1 = 0", fontFamily = 118)
markdown(ui, "note", s.text, formulas = true, mathFont = 118)?
```

## Fonts

Fonts are selected by the `fontFamily` slot. Zero is the UI sans (Inter), 1 the
bundled mono (JetBrains Mono), 2 to 6 the serif, sans and platform faces, and 7
the bundled display face (Lexend Deca). `math` uses New Computer Modern Math. App-loaded fonts go through
`kui.session.fontLoad`. The bundled fonts Inter, JetBrains Mono, Lexend Deca and
Noto are OFL, and New Computer Modern has the GUST Font License; see `assets/licenses`.

A character that none of them has, such as an emoji or a Thai letter, comes from the
fonts of the system. So an emoji looks like the others on that device, and Windows
shows the two letters of a country in place of its flag. A Linux desktop without
emoji needs a font package such as `fonts-noto-color-emoji`.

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

`fontFeatures` turns features of a font on and off as CSS does, such as `fontFeatures = "\"calt\" 0"` for code
without ligatures.

`measureText` tells the height of a font and where the ink of a text ends. Use `textWidth(value, size, family)` for measurement. Put expensive shaping
outside the frame path when you can; the engine caches glyphs and text layout.

Try the [live text input example](../examples/components.md#text-input).
