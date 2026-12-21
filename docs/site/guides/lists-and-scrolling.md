# Lists and scrolling

`scroll(children = ..., height = ..., key = ...)` makes a clipped viewport
whose scroll offset the engine owns. Pointer wheels, touch drags and native
scroll views update it. `KUI_SCRIPT` can send `scroll` events in headless runs.

For a list with many rows use `kui.list.virtualList`. You pass the row labels as
strings, the scroll offset and the viewport height, and keep the offset in your
state:

```kestrel title="rows.kes"
import kui.app.{run, Ui}
import kui.list.{virtualList}
import kui.session.{AppRef, eventScrollPy}
import kui.ui.{Node}

let VIEWPORT := 400.0
let ROW_HEIGHT := 40.0

class Rows {
    public var labels : List[String]
    public var offset : double
    new() {
        this.labels = range(0, 10000).map(index => f"Row {index}").toList()
        this.offset = 0.0
    }
}

function view(s : Rows, mut ui : Ui[Rows]) : Node or Error =
    virtualList(s.labels, s.offset, VIEWPORT, ROW_HEIGHT, overscan = 4, key = "rows")

function scrolled(mut s : Rows, app : AppRef) : Bool or Error with Effects {
    let end := s.labels.length().toDouble() * ROW_HEIGHT - VIEWPORT
    s.offset = (s.offset - eventScrollPy(app)).min(end).max(0.0)
    true
}

run("Rows", 320, 400, Rows(), view, barColor = 0x0C0C11FF, onEvent = scrolled)?
```

`virtualList` builds the rows in the viewport plus `overscan` rows above and
below it. Each row is one line of text, `rowHeight` points tall.

For rows with other content, ask `kui.list.visibleRows` which ones are on
screen and build those:

```kestrel
import kui.list.{visibleRows}
import kui.ui.{Node, column, scroll, spacer, text}

function people(names : List[String], offset : double) : Node {
    let shown := visibleRows(names.length(), offset, viewport = 400.0, rowHeight = 64.0)
    let rows := range(shown.start, shown.end).map(i =>
        column(key = f"person-{i}", height = 64.0, children = [
            text(names.at(i)),
            text(f"Number {i + 1}", size = 12.0),
        ])).toList()
    scroll([spacer(shown.before, key = "above")] + rows + [spacer(shown.after, key = "below")],
           key = "people", height = 400.0, scrollY = offset)
}
```

The spacers stand for the rows above and below, so the content keeps its full
height. A frame holds at most 8,192 elements; a view with more returns an error.

The offset belongs to your app here. The engine stops moving a scroll node once
you set its `scrollY` to a value other than zero, so `onEvent` adds the wheel and
trackpad delta and clamps the result.

Use `scrollTo`, `scrollBy`, `scrollStep` and `scrollAnimateTo` from
`kui.scroll` when a control needs to move a scroller. `Scroller` tracks
position, bounds and thumb geometry. `thumbTop` and `thumbHeight` draw an
overlay scrollbar.

Native scroll and bounce are controlled by `scrollNative` and
`setNativeScroll`. On iOS and Android the system's scroll and bounce are used;
the same Kestrel view code works on the desktop software path.

A wheel notch eases to its new offset over 100 to 200 ms, the way Chromium
moves a page. Trackpad and touch input moves the content with your fingers, in
whole and fractional pixels. With reduced motion on, a notch moves at once.

Try the [live scrollable library example](../examples/components.md#scrollable-list).
