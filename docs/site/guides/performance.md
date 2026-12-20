# Performance

The engine does work when something changes. It diffs the retained node tree,
lays out dirty nodes, batches draws and skips a redraw when no state, event or
animation changed. Keep the view pure and cheap: build only visible virtual
list rows, keep the row labels in your state instead of building the list in
`view`, and do not fetch data in `view`.

Use `kui.session` timing helpers to measure. In headless mode use
`KUI_FRAME_METRICS` and `KUI_FRAME_SAMPLES`; the frame time overlay in Live
Preview shows the same data in a real window. Measure cold start with the
release build, peak RSS over the whole process tree, and package size after
stripping debug symbols.

The Tempo benchmark on a MacBook Pro M2 Max reports 155 ms cold start,
88.7 MB peak RSS and a 1.03 MB package. It is one 390 x 844 screen, five fresh
runs, median. See [Benchmarks](../benchmarks.md) for the method and limits.
