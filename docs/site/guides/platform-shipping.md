# What each platform ships

Packages contain only the app's code and the assets its imports load. The
build computes the asset list and drops other apps' art, fonts and fixtures.

| Target | App code | Engine | Platform files |
|---|---|---|---|
| macOS | `.kes` compiled to C | `libkui.a`, Yoga, QuickJS | app bundle, Info.plist, menu bar |
| Windows | same | same | exe, DLL dependencies or static link, `app.manifest` |
| Linux | same | same, SDL3 | ELF, desktop entry, icon |
| iOS | same | iOS slice of `libkui.a` | app bundle, Info.plist, launch storyboard |
| Android | same | `libmain.so` per ABI | APK, AndroidManifest, drawable resources |

`kui.look` picks the accent, radii, control height, navigation and motion
at compile time. Apple platforms use UIKit/AppKit controls; Android uses
Material; Windows uses Win32 and Mica. All other paths are drawn by the same
engine and look like Kestrel UI.

The [build reference](../reference/build.md) lists the package commands and
CMake options. Never ship a client id, secret or personal fixture in a package.
