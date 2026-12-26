# Lists and scrolling

`scroll(children = ..., height = ..., key = ...)` makes a clipped viewport
whose scroll offset the engine owns. The wheel, a trackpad and a finger move it.
`KUI_SCRIPT` can send `scroll` events in headless runs.

A list of rows with the same height needs only `ui.list`. It builds the rows on
screen, keeps the scroll position and draws a scrollbar:

```kestrel title="people.kes"
import kui.app.{run, Ui, ALIGN}
import kui.ui.{Node, column, row, text}

class People {
    public var names : List[String]
    public var picked : Int
    new() {
        this.names = range(0, 10000).map(index => f"Person {index}").toList()
        this.picked = 0
    }
}

function view(s : People, mut ui : Ui[People]) : Node or Error =
    column(width = ui.width, height = ui.height, children = [
        text(f"Picked: {s.names.at(s.picked)}", key = "picked"),
        ui.list("people", s.names.length(), rowHeight = 56.0, reveal = s.picked,
            row = (mut item, i) => row(key = f"person-{i}", height = 56.0, align = ALIGN.center,
                hoverFillColor = 0x22252EFF, role = "button",
                msg = item.on(move state => { state.picked = i })?,
                children = [text(s.names.at(i))]))?,
    ])

run("People", 360, 480, People(), view, barColor = 0x0C0C11FF)?
```

`row` builds the row at an index and receives a `Ui` of its own, here `item`, to
register the row's handlers. A row can hold anything. Give it a `key` made from
its item, so it keeps its state when items move. The list fills the free space of
its parent unless you set `height`.

Set `reveal` to an index to bring that row into view, for example after an arrow
key changes the selection. The list moves by the shortest distance that shows
the whole row.

A row that scrolls away is removed, so keep what it must remember in your state.
A frame holds at most 8,192 elements; a view with more returns an error.

## Without `Ui`

An app with its own event loop, or a grid, can ask `kui.list.visibleRows` which
rows are on screen and build those:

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
height. The offset belongs to your app here. The engine stops moving a scroll
node once you set its `scrollY` to a value other than zero, so your event handler
adds the wheel and trackpad delta and clamps the result. `kui.session.nodeScrollY`
reads the offset of a node that the engine scrolls, and `scrollToY` moves such a
node once without taking it over.

`kui.list.virtualList` does the same for rows that are one line of text.

## Scroll with a finger

On a phone, and on a computer with a touch screen, a list follows the finger, glides on after a flick and
stops at the next touch. On iOS it stretches at its edge and springs back; elsewhere it stops there. You
write nothing for this.

The first eight points of a drag decide who gets it, and that stays so until the finger leaves:

- A control that keeps its drags, such as a slider for a sideways one.
- Otherwise the innermost list that can move that way. The button under the finger lets go, so a drag never
  presses it.
- Otherwise the app, as `Pan` and `Swipe` events.

A control of your own keeps the finger with `capturePointer`, as [Gestures and input](gestures.md) shows.

## Rows that move

The engine knows a node again by its key, or by its place among nodes of its kind. So a field keeps the focus and
a list its offset when something appears above them. Give each field and each list a `key` of its own: it finds
them even when the box around them moves.

## Move a scroller yourself

Use `scrollTo`, `scrollBy`, `scrollStep` and `scrollAnimateTo` from
`kui.scroll` when a control needs to move a scroller. `Scroller` tracks
position, bounds and thumb geometry. `thumbTop` and `thumbHeight` draw an
overlay scrollbar.

`scrollNative` and `setNativeScroll` hand a `Scroller` to the system's own scroll view on macOS and iOS. On
the other systems the same code gets a finger's drag and glide as `Scroll` events, which `scrollBy` takes.

A wheel notch eases to its new offset over 100 to 200 ms, the way Chromium
moves a page. Trackpad and touch input moves the content with your fingers, in
whole and fractional pixels. With reduced motion on, a notch moves at once.

Try the [live scrollable library example](../examples/components.md#scrollable-list).
