# Coming from SwiftUI

SwiftUI's `body` resembles the Kestrel view function. Kestrel UI is open source
and targets macOS, Windows, Linux, iOS and Android from one source.

| SwiftUI | Kestrel UI |
|---|---|
| `@State` | a field on a state class |
| `body` | `view(state, mut ui)` |
| `VStack` / `HStack` | `column` / `row` |
| `Button(action:label:)` | `button(label, msg, ...)` with `ui.on` |
| `List` | `virtualList` or `scroll` |
| `withAnimation` | `ui.animate` or `transitionMs` |
| `@Environment` | values from `kui.look.look()` and `ui` |
| modifier chain | named arguments on the builder |
| `Picker` | `select` or a native picker on the platform |

```kestrel
--8<-- "examples/getting-started/counter.kes"
```

The engine exposes platform controls where they make sense: Liquid Glass on
Apple platforms, Material on Android, Mica on Windows. `look()` tells the view
which variant is compiled.
