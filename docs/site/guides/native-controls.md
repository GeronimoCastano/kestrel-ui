# Native controls

## Controls in a view

`kui.glass` and `kui.controls` ask for the system's own control while you build the view, and the framework keeps it over
its place in the scene. They scroll, slide and fade with it.

| Function | Of the system | Without it |
| --- | --- | --- |
| `glassButton`, `glassGroup` | Buttons of glass from iOS 26 and macOS 26 | Buttons that the app draws |
| `actionMenu` | The menu of iOS, which opens out of its button | A menu that the app draws |
| `systemSwitch` | The switch of iOS | The node you pass |
| `systemAlert` | The alert of iOS, with a field if you want one | `false`, so show `ui.dialog` |

Tests without a window always get the drawn ones, so a test presses them like any other control.

## The look of a platform

`kui.look.look()` returns the values of the build platform:

```kestrel
public record Look(accent : Int, surfaceRadius : double, controlRadius : double,
    controlHeight : double, windowMaterial : Int, navigation : Int,
    motionMs : double, motionEase : Ease, hover : Bool)
```

Use `look().accent` instead of hardcoding a brand colour. On Apple platforms
`nativeGlass` asks UIKit or AppKit for the system glass control; on Android the
Material controls come from `KestrelNativeUI`; on Windows the window can request
Mica through `nativeWindowMaterial`. `nativeAvailable` tells you whether the
build has the requested control before you rely on it.

These APIs sit in `kui.session` except `look` itself, so their reference
page is marked Advanced. When a native control is unavailable, draw the ordinary
Kestrel control. Do not imitate another product's chrome. Platform names such as
Liquid Glass, Material and Mica describe the OS API; no affiliation is claimed.

Try the [live toggle, checkbox and slider examples](../examples/components.md#toggle).
