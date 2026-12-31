# Your own native code

Kestrel UI covers what most apps need from a system. For the rest, such as Bluetooth, NFC or a company's SDK,
an app brings a few files in C, Objective-C, Swift or Java. This one shows how full the battery is.

## The files

They sit in the folder of your app, with one name:

| File | Built for |
|---|---|
| `power.h` | Names the functions for Kestrel. Every platform needs it. |
| `power.c` | Every platform |
| `power.m`, `power.swift` | macOS and iOS |
| `power.java` | Android |

Bring only the ones that you need. `kestrel run`, `kestrel test`, `make dev` and `tools/package/app.sh` find them.

The header holds plain C functions:

```c title="power.h"
--8<-- "examples/native/battery/power.h"
```

A `boundary` file is the only Kestrel file that may call them. It gives the rest of your app a function with
Kestrel's types:

```kestrel title="power.kes"
--8<-- "examples/native/battery/power.kes"
```

```kestrel title="battery.kes"
--8<-- "examples/native/battery/battery.kes"
```

## macOS and iOS

`@import` links a framework too, so there is no list of them to keep:

```objective-c title="power.m"
--8<-- "examples/native/battery/power.m"
```

In Swift, `@_cdecl` gives a function its C name. The types of the header are there without an import:

```swift
import UIKit

@_cdecl("power_level")
public func powerLevel() -> CInt {
    UIDevice.current.isBatteryMonitoringEnabled = true
    let level = UIDevice.current.batteryLevel
    return level < 0 ? -1 : CInt(level * 100)
}
```

A system that asks the person first wants a reason. Put it into a property list and name that with `APP_PLIST`:

```xml title="reasons.plist"
<plist version="1.0"><dict>
<key>NSBluetoothAlwaysUsageDescription</key><string>Finds your bike lock</string>
</dict></plist>
```

## Android

C reaches Java through JNI, and SDL hands you the two things that it takes, `SDL_GetAndroidJNIEnv` and
`SDL_GetAndroidActivity`:

```c title="power.c"
--8<-- "examples/native/battery/power.c"
```

```java title="power.java"
--8<-- "examples/native/battery/power.java"
```

`FindClass` finds your class on the app's own thread, where `view` and every handler run. Keep the class in a
global reference when another thread needs it.

Name permissions and libraries when you package the app:

```sh
APP_ANDROID_PERMISSIONS="BLUETOOTH_CONNECT BLUETOOTH_SCAN" \
APP_ANDROID_LIBRARIES="com.example:lock-sdk:2.1.0" \
    tools/package/app.sh android battery.kes battery com.example.battery .
```

## Windows and Linux

Both build the C file. A function outside the libraries that Kestrel UI links needs its library's name:
`APP_LIBRARIES="bluetoothapis"` when you package, and `--link bluetoothapis` for `kestrel run`.

## Answers that come later

A handler waits for your function, and the window waits with it. Start slow work, return at once and keep the
answer in the native file under a lock. Then wake the app, from any thread, and your `view` runs and collects the
answer:

```c
void kk_wake(double app); /* from Kestrel UI */

static double window;
void lock_watch(double app) { window = app; }
static void lock_opened(void) { kk_wake(window); }
```

`lock_watch(app.toDouble())` in the `boundary` file hands over the app that `onStart` receives. When you
cannot tell that an answer came, let the app look for it with `ui.after`, and stop when it is there.

Your functions run with the rights of the app, and Kestrel cannot check them. Check sizes and null pointers there,
and test the Kestrel function beside it with `kestrel test`.

## Share it

A folder with a `kestrel.project` is a package. Another app writes `depends battery` and imports `battery.power`,
and its builds bring your native files along. Kestrel's guide to
[packages](https://github.com/GeronimoCastano/kestrel/blob/main/docs/packages.md) shows how to take one from Git.
