# Packaging reference

The scripts under `tools/package/` are the packaging surface. The most used
entry points are:

| Script | Purpose |
|---|---|
| `app.sh` | package one source for Windows, Linux, iOS, iPadOS or Android |
| `linux_app.sh` | link Linux C output and make a tar archive |
| `ios_engine.sh` | build the engine for the selected Apple SDK |
| `resources.py` | stage files from the compiler manifest |
| `macos_apps.sh` | build and package a macOS app bundle |
| `macos_app.kes` | build and package one Kestrel source as a macOS `.app` |
| `windows_cross.sh` | MinGW cross-build for x64 Windows |
| `linux_installers.sh` | AppImage and `.deb` packages from built Linux programs, on Debian or Ubuntu |
| `ios_ipa.sh` | build a simulator or device IPA for one app |
| `android_apps.sh` | Android APK per app listed in `ANDROID_APPS` |
| `assets.py` | discover the assets an app loads from its imports |
| `copy_assets.sh` | copy only those assets into a package |
| `release_sums.sh` | write `SHA256SUMS` for the files in a folder |

The macOS script includes the Chat helper when available. Other platform
scripts build the UI without that helper. See [Chat setup](../samples/chat.md)
and [Music setup](../samples/kmusic.md) for account and playback requirements.
The iOS build defaults to the simulator. Use `ios_sign_device.sh` separately for a device. The Android script produces debug APKs.

## Package one app

From a UI checkout, choose the command for your target. The last two arguments
are the application identifier and the project root. For a separate package,
pass its entry file and its own root. Use a lowercase name starting with a
letter and containing only letters and digits. Use your own identifier for distribution.

```sh
src=docs/site/examples/getting-started/counter.kes
tools/package/app.sh windows "$src" counter org.example.counter .
tools/package/app.sh linux "$src" counter org.example.counter .
tools/package/app.sh ios-simulator "$src" counter org.example.counter .
tools/package/app.sh ios "$src" counter org.example.counter .
tools/package/app.sh android "$src" counter org.example.counter .
```

- **Windows x64** uses MinGW, Ninja and vcpkg with x64-mingw-static on an
  Apple Silicon host. Extract `build/windows/dist/counter-windows-x64.zip`
  and keep the assets next to `counter.exe`.
- **Linux** builds on Linux with Clang, CMake, Ninja, the engine dependencies
  and Kestrel. Extract `build/linux-<architecture>/dist/counter.tar.gz` and
  launch `counter/AppRun`. The target needs compatible system libraries.
  For cross compilation, emit C and a same-stem JSON manifest with
  `kestrel build --target linux-aarch64 --emit-c build/counter.c --manifest build/counter.json "$src"`
  and run `tools/package/linux_app.sh build/counter.c "$src" counter` on
  Linux with the same absolute include paths available.
- **iPhone and iPad** share one universal device family declaration. Use
  Xcode, Ninja and vcpkg arm64-ios-simulator or arm64-ios with static SDL3.
  Install `build/ios-simulator/counter.app` on an arm64 simulator. The device
  output `build/ios/counter.ipa` is unsigned. Sign and provision before use.
  Build dependencies for the intended minimum OS version.
- **Android arm64** produces `build/android/dist/counter.apk` for debugging.
  Use JDK 21, SDK 35, NDK 28.2.13676358 and vcpkg arm64-android. Link the
  SDL 3.4.20 source directory at `platform/android/app/jni/SDL` before building.

These commands package the UI and files declared with `fs.resource`.
Use the resource API for project-owned files. Arbitrary computed paths and
external helper programs require their own staging. Scripts share build
directories, so run one build at a time for a given target.

## Generic macOS app bundles

`macos_app.kes` packages one source without adding it to `macos_apps.sh`, which
is reserved for the bundled demo apps:

```sh
kestrel run tools/package/macos_app.kes -- path/to/main.kes \
    --name "My App" --bundle-id com.example.myapp --version 0.1.0 --out build/apps
```

The packager is a Kestrel program and uses the standard filesystem and process
libraries. It runs `kestrel build --manifest`, copies the declared `fs.resource` files
beside the executable (where they resolve at runtime), writes the bundle's
`Info.plist`, and adds the three built-in font faces and Kestrel UI licences
under `Contents/Resources/assets`. A source outside this repository uses the
same `KESTREL_BIN`, `KESTREL_LIBRARY_PATH` and `LIBRARY_PATH` environment as a
direct build, and `--root` selects its package folder; pass `--ui-root` when
the packager is invoked from outside this repository. `--extra-resource PATH`
copies a source-owned file or folder beside the executable and may be repeated;
use it for font source notes and licences. `--icon FILE.icns` sets the app icon.

When `dylibbundler` is installed, non-system libraries are copied into
`Contents/Frameworks` and their install names are rewritten to
`@executable_path/../Frameworks`. On macOS the bundle is then signed ad hoc and
verified with `codesign --verify --deep --strict`.

The scripts write under `build/` unless a variable below says otherwise.

| Variable | Read by | Meaning |
|---|---|---|
| `ANDROID_BUNDLE` | Android | Application ID |
| `KUI_SOURCE`, `KUI_PROJECT` | single-app builds | Absolute entry and package root set by app.sh |
| `KUI_APK` | resource staging | Stage resources in the APK asset tree |
| `KESTREL_LIBRARY_PATH` | single-app builds | Includes this checkout for external projects |
| `KESTREL_BIN` | macOS Makefile | Compiler path for app bundles |
| `KESTREL` | iOS, Android, Windows | Compiler to use. Default: the release build in `../kestrel` |
| `ANDROID_APPS`, `IOS_APPS`, `LINUX_APPS`, `WINDOWS_APPS` | the platform's script | Apps to build, as `name:source` pairs separated by spaces |
| `MACOS_APPS_OUT` | `app.sh` | package one source for Windows, Linux, iOS, iPadOS or Android |
| `linux_app.sh` | link Linux C output and make a tar archive |
| `ios_engine.sh` | build the engine for the selected Apple SDK |
| `resources.py` | stage files from the compiler manifest |
| `macos_apps.sh` | Folder for the bundles. Default: `build/apps` |
| `IOS_PLATFORM` | `ios_ipa.sh` | `simulator` or `device` |
| `IOS_SOURCE`, `IOS_NAME`, `IOS_BUNDLE` | `ios_ipa.sh` | The app's source file, name and bundle identifier |
| `IOS_ICON_SOURCE` | `ios_ipa.sh` | Image for the app icon |
| `IOS_OBJC_SOURCE` | `ios_ipa.sh` | Compile this Objective-C file instead of a Kestrel app |
| `IOS_OUT`, `IOS_ENGINE_BUILD` | `ios_ipa.sh` | Output folder and engine build folder |
| `VCPKG_PREFIX`, `SDL_PREFIX` | iOS, macOS x64, Windows | Installed libraries to link |
| `VCPKG_ROOT` | `android_engine.sh` | vcpkg checkout |
| `ANDROID_HOME`, `ANDROID_NDK_HOME`, `ANDROID_NDK_VERSION`, `JAVA_HOME` | Android | SDK, NDK and JDK |
| `SDL3_VERSION` | smoke scripts | SDL release to build |
| `BIN` | `linux_installers.sh` | Folder with the built programs, one per app. Required |
| `ROOT`, `OUT` | `linux_installers.sh` | Source tree and output folder. Defaults: `/src` and `/out` |
| `VERSION`, `ARCH` | `linux_installers.sh` | Package version, and `x86_64` or `aarch64` |
| `APPIMAGE_RUNTIME` | `linux_installers.sh` | AppImage runtime file to use instead of downloading it |

A release bundle is self-contained except for platform system libraries. It
carries its own fonts, app icons and licences. `make docs.coverage` fails when a
script reads a variable that is missing here.
