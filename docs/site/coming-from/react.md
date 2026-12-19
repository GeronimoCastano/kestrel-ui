# Coming from React

A React component maps to a state class and a view function. There is no hook
system and no virtual DOM; the engine diffs its retained tree.

| React | Kestrel UI |
|---|---|
| `useState` | a `var` field on a state class |
| component function | `view(state, mut ui) : Node or Error` |
| JSX element | `column`, `row`, `box`, `text`, `button`, ... |
| `onClick={() => setCount(count + 1)}` | `ui.on(t => { t.count += 1 })` and `msg =` |
| `{items.map(...)}` | a Kestrel list comprehension or loop |
| CSS transition | `transitionMs` + `ease` on the node |
| `useEffect` | an explicit controller called before `render`, or `onEvent` in the low-level loop |
| key prop | `key = "..."`; the value is visible in tests and Live Preview |

The counter app has the same shape in both languages:

```kestrel
--8<-- "examples/getting-started/counter.kes"
```

The difference is where work happens. In React you subscribe to state; here
`run` rebuilds the scene after a handler, and the engine works only on changed
nodes. Do not keep node handles in state.
