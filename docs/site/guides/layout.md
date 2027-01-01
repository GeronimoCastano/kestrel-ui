# Layout

`column`, `row` and `box` are flex container nodes. They accept a list of
children, a `key`, gaps, padding and margins in logical points, alignment,
sizing constraints, position and clipping. `Node` in `kui.ui` lists the
complete set.

- `column(children = [...], gap = 8.0, padding = 16.0,
       align = ALIGN.center, justify = JUSTIFY.center)`
- `row` uses the same controls on the horizontal axis.
- `box` paints a rectangle, border, radius, shadow and optional children.
- `width = 0.0` asks for the intrinsic size; use `widthPercent` for a share of
  the parent. `maxWidth = -1.0` is unset. State the unit in parameter docs.
- `spacer(height)` adds fixed space. `grow = 1.0` takes the free space on a
  flex axis.

## Alignment

`ALIGN` and `JUSTIFY` are records of named integer constants. Do not remember the
numbers: `ALIGN.center`, `JUSTIFY.spaceBetween`. `alignSelf` overrides one child.
Positions are `STATIC`, `RELATIVE`, `ABSOLUTE`, `FIXED` and `STICKY`.

## Safe areas

The root view fills `ui.safeWidth` by `ui.safeHeight`. The engine positions the
root inside the title bar, status bar, home indicator and display cutout.
`ui.safeTop` and `ui.safeBottom` let a scrolling child end under the controls.

The root always ends at the safe area. To draw beneath it, as a list behind a search bar does, give a child more than that
height: `scroll(rows, height = ui.safeHeight + ui.safeBottom)` runs to the edge of the screen. `ABSOLUTE` still counts
from the safe area, so `bottom = -ui.safeBottom` is the edge of the screen and `top = -ui.safeTop` the upper one.

## Scroll and lists

`scroll(children = ..., height = ...)` clips one viewport. With `grow = 1.0` in place of a height it takes the
space that is left, so a bar below it stays in the window:

```kestrel
column(height = ui.safeHeight, children = [
    scroll([text(line) for line in s.lines], grow = 1.0),
    ui.input("draft", s.draft, move (chat, words) => { chat.draft = words }),
])
```

For long lists use `ui.list` so only visible rows are built.

Try the [live row and column example](../examples/components.md#row-and-column).
