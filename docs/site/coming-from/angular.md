# Coming from Angular

Kestrel UI keeps state and a pure view, but has no decorators, dependency
injection container or template compiler.

| Angular | Kestrel UI |
|---|---|
| component class fields | state class fields |
| template binding | arguments passed to view builders |
| `(click)` | `ui.on(t => { ... })` |
| `*ngIf` / `*ngFor` | `if` and `children` built by a loop |
| pipes | ordinary functions |
| service | a module or an explicit controller passed to the view |
| `ngOnInit` | code before the loop or the low-level `onStart` hook |
| CSS animations | `transitionMs`, `ease`, `sketch.keyframes` |

```kestrel
--8<-- "examples/getting-started/counter.kes"
```

An app does not need a change-detection tree. `run` rebuilds the view after a
message and the engine diffs it. Prefer one state object for a screen and pass
read-only values to child builders.
