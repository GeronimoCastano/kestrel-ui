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
below it. Each row is one line of text, 40 points tall, so pass `40.0` as
`rowHeight`. For rows with other content or another height, build the visible
slice yourself and put it in a `scroll` node.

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
