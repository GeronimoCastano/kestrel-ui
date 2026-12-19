# Lists and scrolling

`scroll(children = ..., height = ..., key = ...)` makes a clipped viewport
whose scroll offset the engine owns. Pointer wheels, touch drags and native
scroll views update it. `KUI_SCRIPT` can send `scroll` events in headless runs.

For a list with many rows use `kui.list.virtualList`:

```kestrel
virtualList(count, rowHeight = 44.0, key = "rows", height = 400.0,
            row = (index : Int) => text(f"Row {index}"))
```

Only the visible rows (and a small overscan) are built. The row callback must
be cheap. Use `scrollTo`, `scrollBy`, `scrollStep` and `scrollAnimateTo` from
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
