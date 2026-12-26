# Styling and colors

Colors are `Int` values in `0xRRGGBBAA` order. `0` on an optional colour argument
means "unset, keep the state's colour". Use `TRANSPARENT` (`0xFFFFFF00`) when an
alpha-zero colour must overwrite another one. `stylevalues.color("#RRGGBBAA")`
parses the same bytes; it also accepts `#RGB`, `#RGBA` and `#RRGGBB`.

`kui.stylevalues` gives typed values for the common properties:

- `Length` (`Auto`, `Pixels(double)`, `Percent(double)`), `pixels()`, `percent()`
- `Dimensions`, `Edges`, `Color`, `Transform`
- `Alignment`, `Justification`, `FlexDirection`, `Position`, `Overflow`
- `frame()`, `flex()`, `paint()`, `placement()`, `transition()`, `state()`

The `box` and `column` functions in `stylevalues` return `Node or Error` and
validate their inputs. The raw `kui.ui` constructors take `double` and
`Int` directly and do less validation. Use the raw constructors in generated
scenes; use the typed helpers for an app.

## One theme for the app

Set `ui.theme` at the top of the view. Controls, fields, icons, text without a color of its own and the
window behind them follow it, in every window and popover:

```kestrel
function view(s : Notes, mut ui : Ui[Notes]) : Node or Error {
    ui.theme = W_LIGHT
    column([text("Notes"), text("3 open", textColor = ui.theme.muted), button("Add", add)], padding = 24.0)
}
```

`W_DARK` is the theme of an app that sets none. `update` makes your own from it or from `W_LIGHT`:

```kestrel
const BRAND := W_LIGHT.update(accent = 0x0A7D4FFF, accentHover = 0x086B43FF,
                              accentPress = 0x065A38FF, glow = 0x0A7D4F40)
```

A new `accent` needs its own `accentHover`, `accentPress` and `glow`. `ui.theme` holds the colors for your
own boxes and text, such as `ui.theme.surface` for a card. One control can differ: `button("Delete", remove, theme = RED)`.

## Light and dark

`ui.dark` says whether the person's system shows dark windows. The app draws again when the person changes
the setting:

```kestrel
ui.theme = if ui.dark then W_DARK else W_LIGHT
```

The example [`theme/settings.kes`](../examples/ui/theme/settings.kes) holds a whole page. An app with both looks
leaves out the `barColor` of `run`, and the title bar or the phone's status bar takes the color of the page.

A page printed or saved as a PDF gets `ui.dark = false` and starts with `W_LIGHT`, because paper is white. In a test,
`testApp(Page(), view, dark = false)` shows the light side, and `KUI_SYSTEM_THEME=light` does the
same for a run of the app.

## Transitions and states

Transitions use milliseconds and cubic Bezier control points:

```kestrel
public const EASE : Ease = Ease(0.25, 0.1, 0.25, 1.0)
box(radius = 12.0, transitionMs = 180.0, ease = EASE, ...)
```

Hover and focus variants exist with `hoverFillColor`, `focusBorderColor`, and
so on. On touch devices hover does not apply; use `look().hover` to branch.

Try the [live button and input examples](../examples/components.md#button).
