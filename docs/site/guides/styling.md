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

## Themes for controls

The controls in `kui.widgets` take a `theme`. `W_DARK` is the default, `W_LIGHT` is
its light counterpart, and `update` makes your own from either one:

```kestrel
import kui.widgets.{W_DARK, W_LIGHT, slider}

let brand := W_LIGHT.update(accent = 0x0A7D4FFF, accentHover = 0x086B43FF,
                            accentPress = 0x065A38FF, glow = 0x0A7D4F40)
slider(0.4, "Volume", 1, key = "volume", theme = brand)
```

A new `accent` needs its own `accentHover`, `accentPress` and `glow`.

## Light and dark

`ui.dark` says whether the person's system shows dark windows. Choose your colours and the
controls' theme from it, and the app draws again when the person changes the setting:

```kestrel ignore
let look := if ui.dark then NIGHT else DAY
let theme := if ui.dark then W_DARK else W_LIGHT
```

`NIGHT` and `DAY` are records of your own colours. The example
[`theme/settings.kes`](../examples/ui/theme/settings.kes) holds a whole page. An app with one look
ignores `ui.dark` and passes the same theme everywhere. An app with both leaves out the `barColor` of
`run`, and the title bar or the phone's status bar takes the color of the page.

A page printed or saved as a PDF gets `ui.dark = false`, because paper is white. In a test,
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
