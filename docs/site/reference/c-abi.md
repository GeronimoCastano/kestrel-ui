# C ABI

The engine exposes a flat C ABI. Handles are opaque `int64_t` values; strings
are UTF-8; there are no callbacks and no structs passed by value. The headers
are in `engine/include/kui/`:

- `kui.h` — window lifecycle, node tree, style properties, events, audio,
  database, menus, accessibility and native controls
- `kui_dom.h` — retained DOM and CSSOM for the converter
- `kui_js.h` — the optional QuickJS host
- `kui_kestrel.h` — generated mirror used by the Kestrel framework
- `kui_worker.h` — background worker start and join

[C functions](c-functions.md) lists every function with its signature and the
comment from the header. Ownership stays with the engine unless a header says the
caller owns a string or a node. Free a returned string with its paired free
function.

The engine is C11 and may be called from C++. Export names are not stable as a
binary ABI across versions; source compatibility is the v1 promise.
