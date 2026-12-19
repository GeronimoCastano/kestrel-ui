# Coming from Flutter

Flutter and Kestrel UI both draw a native executable. Flutter carries the Dart
runtime and its own widget renderer; Kestrel UI compiles Kestrel to C and uses
a C11 engine with platform controls.

| Flutter | Kestrel UI |
|---|---|
| `StatefulWidget` + `State` | a state class plus `view` |
| `setState` | change a field in a `ui.on` handler |
| `Column` / `Row` | `column` / `row` |
| `Container` | `box` |
| `Text` | `text` |
| `ElevatedButton` | `button` |
| `ListView.builder` | `virtualList` |
| `AnimationController` | `ui.animate` or `transitionMs` |
| `Theme.of(context)` | `kui.look.look()` |
| `pubspec.yaml` assets | app imports; `tools/package/assets.py` |

```kestrel
--8<-- "examples/getting-started/counter.kes"
```

You do not rebuild a widget object tree by hand. `view` returns a `Node` built by
functions, and the engine keeps the retained tree. The [benchmark](../benchmarks.md)
compares a minimal Tempo port on both stacks.
