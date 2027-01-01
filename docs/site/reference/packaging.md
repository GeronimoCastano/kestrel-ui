# Packaging reference

The scripts under `tools/package/` are the packaging surface. The most used
entry points are:

| Script | Purpose |
|---|---|
| `app.sh` | package one source for macOS, Windows, Linux, iOS, iPadOS or Android |
| `macos_app.sh` | universal macOS app and disk image for one source, for macOS 13 and later |
| `linux_app.sh` | link Linux C output and make a tar archive, a `.deb` and an AppImage |
| `macos_sign.sh` | sign a macOS app, have Apple notarize it and write its zip and disk image. `macos_app.sh` runs it |
| `associations.py` | write the links and file types an app opens in each system's format |
| `windows_installer.nsi` | Windows installer for one app, used by `windows_cross.sh` when NSIS is installed |
| `library_licenses.sh` | collect the licences of statically linked libraries |
| `ios_engine.sh` | build the engine for the selected Apple SDK |
| `resources.py` | stage files from the compiler manifest |
| `macos_apps.sh` | build and package a macOS app bundle |
| `macos_app.kes` | build one Kestrel source as a macOS `.app` for this Mac, with Homebrew libraries |
| `windows_cross.sh` | MinGW cross-build for x64 Windows |
| `linux_installers.sh` | AppImage and `.deb` packages from built Linux programs, on Debian or Ubuntu |
| `ios_ipa.sh` | build a simulator or device IPA for one app |
| `android_apps.sh` | Android APK per app listed in `ANDROID_APPS` |
| `assets.py` | discover the assets an app loads from its imports |
| `copy_assets.sh` | copy only those assets into a package |
| `release_sums.sh` | write `SHA256SUMS` for the files in a folder |
| `release.py` | sign a folder of packages, and publish it as a GitHub release, for [app updates](../guides/updates.md) |
| `ios_bundle.py` | write `Info.plist`, the privacy manifest and the icon of an iPhone app, and check it for the App Store |
| `ios_store.sh` | sign an iPhone and iPad app for the App Store and send it |
| `macos_store.sh` | sign a Mac app in a sandbox for the Mac App Store and send it |
| `windows_msix.py` | pack a Windows app for Microsoft Store |
| `android_check.py` | refuse an Android bundle that Google Play would refuse |
| `linux_metainfo.py` | write the description that Linux app stores show |
| `app_info.py` | write `app.json`, which tells a packaged app its name and version |

The macOS script includes the Chat helper when available. Other platform
scripts build the UI without that helper. See [Chat setup](../samples/chat.md)
and [Music setup](../samples/kmusic.md) for account and playback requirements.
The iOS build defaults to the simulator. Use `ios_sign_device.sh` separately for a device. The Android script produces debug APKs unless `ANDROID_RELEASE` is `1`.

## Package one app

From a UI checkout, choose the command for your target. The last two arguments
are the application identifier and the project root. For a separate package,
pass its entry file and its own root. Use a lowercase name starting with a
letter and containing only letters and digits. Use your own identifier for distribution.

```sh
src=docs/site/examples/getting-started/counter.kes
tools/package/app.sh macos "$src" counter org.example.counter .
tools/package/app.sh windows "$src" counter org.example.counter .
tools/package/app.sh linux "$src" counter org.example.counter .
tools/package/app.sh ios-simulator "$src" counter org.example.counter .
tools/package/app.sh ios "$src" counter org.example.counter .
tools/package/app.sh android "$src" counter org.example.counter .
```

- **macOS** produces `build/macos/dist/counter-1.0.0-macos.dmg` and a `.zip`,
  with one app for Apple Silicon and Intel. It links static vcpkg libraries
  built with the triplets in `tools/package/triplets`, so it runs on macOS 13
  and later instead of only on the version that built it. The signature is ad
  hoc unless `MACOS_IDENTITY` names a certificate. With a notary login the script
  also has Apple [notarize the app](../guides/updates.md#sign-and-notarize-the-mac-app).
- **Windows x64** uses MinGW, Ninja and vcpkg with x64-mingw-static. Extract
  `build/windows/dist/counter-windows-x64.zip` and keep the assets next to
  `counter.exe`. With `makensis` on the path the script also writes
  `counter-windows-x64-setup.exe`, which installs for the current user.
- **Linux** builds on Linux with Clang, CMake, Ninja, the engine dependencies
  and Kestrel. Extract
  `build/linux-<architecture>/dist/counter-1.0.0-linux-<architecture>.tar.gz`
  and launch `counter/AppRun`. The package carries its text and database
  libraries and needs a C library at least as new as the build system's. The
  script writes a `.deb` where `dpkg-deb` exists, and an AppImage when
  `APPIMAGE_RUNTIME` names a runtime.
  For cross compilation, emit C and a same-stem JSON manifest with
  `kestrel build --target linux-aarch64 --emit-c build/counter.c --manifest build/counter.json "$src"`
  and run `tools/package/linux_app.sh build/counter.c "$src" counter` on
  Linux with the same absolute include paths available.
- **iPhone and iPad** share one universal device family declaration. Use
  Xcode, Ninja and vcpkg arm64-ios-simulator or arm64-ios with static SDL3.
  A simulator build skips the optimiser, so it is quick to build and slow to run. Set `APP_OPTIMIZE=2` to measure speed.
  Install `build/ios-simulator/counter.app` on an arm64 simulator. The device
  output `build/ios/counter.ipa` is unsigned. Sign and provision before use.
  Build dependencies for the intended minimum OS version.
- **Android arm64** produces `build/android/dist/counter.apk` for debugging.
  Use JDK 21, SDK 36, NDK 28.2.13676358 and vcpkg arm64-android. Link the
  SDL 3.4.20 source directory at `platform/android/app/jni/SDL` before building.

The targets `ios-store`, `macos-store`, `android-store` and `windows-store` make the file that a store takes.
See [App stores](../guides/stores.md).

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

`--link z` adds a library that the app's own
[native code](../guides/native-code.md) calls. `--scheme counter` makes the app open `counter://` links,
`--file-type md` puts it in the Open With menu of `.md` files, and `--opens-folders` in that of folders.
All but the last may be repeated. The links and paths arrive in `onOpen`.

When `dylibbundler` is installed, non-system libraries are copied into
`Contents/Frameworks` and their install names are rewritten to
`@executable_path/../Frameworks`. On macOS the bundle is then signed ad hoc and
verified with `codesign --verify --deep --strict`.

The scripts write under `build/` unless a variable below says otherwise.

| Variable | Read by | Meaning |
|---|---|---|
| `ANDROID_BUNDLE` | Android | Application ID |
| `KUI_SOURCE`, `KUI_PROJECT` | single-app builds | Absolute entry and package root set by app.sh |
| `APP_TITLE`, `APP_VERSION`, `APP_ICON` | macOS, Windows, Linux | Display name, version and icon (`.icns`, `.ico` or `.png`) |
| `APP_LAUNCH_COLOR` | iOS | The colour while the app opens, until its first frame: `1644F9`, or `FFFFFF,101010` for light and dark. Without it iOS shows white or black |
| `APP_ID` | macOS, Windows, Linux | Identifier in `app.json`. `app.sh` sets it from its fourth argument |
| `APP_NAME` | `copy_assets.sh` | Program name in `app.json`; without it no `app.json` is written. `app.sh` sets it |
| `APP_MICROPHONE` | macOS, iOS, Android | The sentence the system shows when it asks whether the app may record; an app that uses `Recorder` needs it |
| `APP_CAMERA` | macOS, iOS, Android | The sentence the system shows when it asks whether the app may use the camera; the scripts set one for an app that opens a `Camera` |
| `APP_PLAYS_ON` | iOS, Android | `1` lets the app play sound behind other apps; the scripts set it for an app that calls `Player.nowPlaying` |
| `APP_UNLOCK` | iOS, Android | The sentence iOS shows the first time an app asks for Face ID; the scripts set one for an app that calls `ui.unlock` |
| `APP_FIREBASE` | Android | The file `google-services.json` of the Firebase project, for an app that uses `kui.push` |
| `APP_LOCATION` | macOS, iOS, Android | The sentence the system shows when it asks whether the app may know where the device is; an app that uses `ui.location` needs it |
| `APP_SCHEMES` | all platforms | Links the app opens, such as `counter` for `counter://`, separated by spaces |
| `APP_FILE_TYPES` | macOS, Windows, Linux | Extensions of the files the app opens, separated by spaces |
| `APP_SINGLE_INSTANCE` | Windows, Linux | `1` lets one copy run at a time. An app with links or file types does so anyway |
| `APP_LIBRARIES` | Windows, Linux, Android | System libraries that the app's [own native files](../guides/native-code.md) call, separated by spaces |
| `APP_ANDROID_LIBRARIES` | Android | Libraries from Maven for those files, as `group:name:version` |
| `APP_ANDROID_PERMISSIONS` | Android | Permissions for those files, such as `BLUETOOTH_CONNECT` |
| `APP_PLIST` | macOS, iOS | Property list whose keys go into `Info.plist`, for example a Bluetooth message |
| `MACOS_ENTITLEMENTS` | `macos_sign.sh` | Property list of entitlements for the signature |
| `MACOS_PROFILE` | `macos_sign.sh` | Provisioning profile of the app, which `kui.push` needs; the signature gets the rights it names |
| `MACOS_NOTARY_PROFILE` | `macos_sign.sh` | Login that `xcrun notarytool store-credentials` saved |
| `MACOS_NOTARY_KEY`, `MACOS_NOTARY_KEY_ID`, `MACOS_NOTARY_ISSUER` | `macos_sign.sh` | App Store Connect API key for a build server: the `.p8` file, its ID and its issuer |
| `KUI_UPDATE_KEY` | `release.py` | The private signing key, for a build server without the key file |
| `APP_LICENSES` | macOS, Windows, Linux | Folder with the app's own licence and those of its fonts and data |
| `APP_SUMMARY`, `APP_CATEGORIES`, `APP_MAINTAINER` | `linux_app.sh` | Desktop entry and `.deb` fields |
| `APP_BUILD`, `MACOS_ARCHS`, `MACOS_MINIMUM`, `MACOS_IDENTITY` | `macos_app.sh` | Build number, architectures, oldest macOS and signing identity |
| `APP_CATEGORY` | macOS, iOS | Place in Apple's stores, such as `public.app-category.utilities` |
| `APP_ORIENTATION` | iOS | `portrait`, `landscape` or `any` on a phone. Default: `portrait` |
| `APP_PRIVACY` | iOS | Property list that joins the privacy manifest, with what the app collects |
| `APP_PICTURE` | `windows_msix.py` | Square PNG for the tiles |
| `APP_LICENSE`, `APP_DEVELOPER`, `APP_HOMEPAGE`, `APP_DESCRIPTION`, `APP_SCREENSHOTS` | Linux | SPDX licence, maker, web page, a text file and addresses of pictures for Linux app stores |
| `SOURCE_DATE_EPOCH` | `linux_metainfo.py` | Day of the release, in seconds since 1970. Default: today |
| `IOS_IDENTITY`, `IOS_PROFILE` | `ios_store.sh` | Apple Distribution certificate and App Store profile |
| `IOS_TRIPLET` | `ios_engine.sh` | vcpkg triplet of the libraries. Default: `arm64-ios` or its simulator form. `ios_ipa.sh` prefers `kui-arm64-ios` when it is installed |
| `MACOS_STORE` | `macos_app.sh` | `1` signs for the Mac App Store. `app.sh macos-store` sets it |
| `MACOS_INSTALLER` | `macos_store.sh` | Certificate that signs the package for the store |
| `STORE_KEY`, `STORE_KEY_ID`, `STORE_ISSUER` | `ios_store.sh`, `macos_store.sh` | App Store Connect API key, with which Apple checks the app |
| `STORE_UPLOAD` | `ios_store.sh`, `macos_store.sh` | `1` also sends the app |
| `ANDROID_RELEASE` | `android_apps.sh` | `1` makes a release bundle and APK. `app.sh android-store` sets it |
| `ANDROID_KEYSTORE`, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD` | `android_apps.sh` | Your upload key for Google Play |
| `WINDOWS_STORE` | `windows_cross.sh` | `1` also makes an MSIX. `app.sh windows-store` sets it |
| `WINDOWS_STORE_NAME`, `WINDOWS_STORE_PUBLISHER`, `WINDOWS_STORE_PUBLISHER_NAME` | `windows_msix.py` | The names under Product identity in Partner Center |
| `WINDOWS_SIGN` | `windows_cross.sh` | Command that signs the file named after it |
| `KUI_APK` | resource staging | Stage resources in the APK asset tree |
| `KESTREL_LIBRARY_PATH` | single-app builds | Includes this checkout for external projects |
| `KESTREL_BIN` | macOS Makefile | Compiler path for app bundles |
| `KESTREL` | iOS, Android, Windows | Compiler to use. Default: the release build in `../kestrel` |
| `ANDROID_APPS`, `IOS_APPS`, `LINUX_APPS`, `WINDOWS_APPS` | the platform's script | Apps to build, as `name:source` pairs separated by spaces |
| `MACOS_APPS_OUT` | `macos_apps.sh` | Folder for the bundles. Default: `build/apps` |
| `IOS_PLATFORM` | `ios_ipa.sh` | `simulator` or `device` |
| `IOS_SOURCE`, `IOS_NAME`, `IOS_BUNDLE` | `ios_ipa.sh` | The app's source file, name and bundle identifier |
| `IOS_ICON_SOURCE` | `ios_ipa.sh` | Image for the app icon |
| `IOS_OBJC_SOURCE` | `ios_ipa.sh` | Compile this Objective-C file instead of a Kestrel app |
| `IOS_OUT`, `IOS_ENGINE_BUILD` | `ios_ipa.sh` | Output folder and engine build folder |
| `VCPKG_PREFIX`, `SDL_PREFIX` | iOS, macOS x64, Windows | Installed libraries to link |
| `VCPKG_ROOT` | Android, macOS, Windows | vcpkg checkout. Default: `~/vcpkg` |
| `ANDROID_HOME`, `ANDROID_NDK_HOME`, `ANDROID_NDK_VERSION`, `JAVA_HOME` | Android | SDK, NDK and JDK |
| `SDL3_VERSION` | smoke scripts | SDL release to build |
| `BIN` | `linux_installers.sh` | Folder with the built programs, one per app. Required |
| `ROOT`, `OUT` | `linux_installers.sh` | Source tree and output folder. Defaults: `/src` and `/out` |
| `VERSION`, `ARCH` | `linux_installers.sh` | Package version, and `x86_64` or `aarch64` |
| `APPIMAGE_RUNTIME` | `linux_installers.sh` | AppImage runtime file to use instead of downloading it |

A release bundle is self-contained except for platform system libraries. It
carries its own fonts, app icons and licences. `make docs.coverage` fails when a
script reads a variable that is missing here.
