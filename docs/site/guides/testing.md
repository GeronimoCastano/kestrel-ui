# Testing headless

The engine runs without a window when `KUI_HEADLESS=1`. Deterministic frames
need a fixed `KUI_FRAME_MS`; `KUI_FRAMES` stops the loop after that many frames.
`KUI_SNAPSHOT` writes the last frame as PNG and `KUI_TREE` dumps the semantic
and accessibility tree as JSON.

`KUI_SCRIPT` reads JSON lines. A click by element key looks like:

```json
{"type":"click","target":"add"}
{"type":"wait","frames":4}
```

`KUI_SNAPSHOT_DIR` plus `KUI_SNAPSHOT_FROM` writes one PNG per frame. Use
`KUI_SCALE=2` for docs clips. Compare a committed image by hash or PSNR.

`KUI_LIVE=3` with `KUI_HEADLESS=1` keeps the app running without a window. It
reads the same JSON lines from standard input as they arrive, and writes frames
to file descriptor 3: one JSON line with the size, the cursor and the changed
rectangles, then the RGBA bytes of those rectangles. Answer each frame with
`{"type":"ack"}`. The VS Code preview runs this way.

The engine tests use CTest. Framework tests run through `make test.kui`.
The `docs/site/examples/` directory is the source of truth for docs examples;
CI compiles every `.kes` file and re-renders clips in check mode. A headless
frame is evidence, not a substitute for a GPU test on a real window.

`make docs.examples` compiles every `.kes` under `docs/site/examples/` and
re-renders the clips under `docs/site/examples/ui/`, failing when a committed
clip is stale. It also builds each code block in a page that imports KUI and
calls `run`. It lists the other blocks as fragments and does not compile them, so
print a complete program when you show how to call a function.
