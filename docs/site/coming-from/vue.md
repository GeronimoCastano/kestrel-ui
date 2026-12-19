# Coming from Vue

Vue's template and reactivity map to a Kestrel state class and a view function.
There is no `ref` unwrapping or watcher graph.

| Vue | Kestrel UI |
|---|---|
| `ref(0)` / `reactive(...)` | `public var` on a state class |
| `<template>` | `view(state, mut ui)` |
| `@click="count++"` | `ui.on(t => { t.count += 1 })` |
| computed property | a function that derives from state |
| `v-if` / `v-for` | `if` expression and a Kestrel loop or map |
| `<component :is>` | a `match` on a route value returning `Node` |
| `<Transition>` | `transitionMs`, `ease` and property flags |
| scoped CSS | typed arguments and `stylevalues` |

```kestrel
--8<-- "examples/getting-started/counter.kes"
```

`ui.on` returns a message id that the native node carries. The handler list is
rebuilt each scene, so stale message ids cannot reach a new handler.
