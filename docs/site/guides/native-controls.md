# Native controls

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
