# Run on iPhone and Android

This walkthrough builds Tempo for an ARM64 simulator or emulator on Apple
silicon. Start with the [desktop build](../reference/build.md) and work
from the repository root. Both builds use vcpkg with SDL3, FreeType,
HarfBuzz, FriBidi, libunibreak and SQLite installed for the target.
The commands assume vcpkg lives in `$HOME/vcpkg`.

## iOS simulator

Install Xcode and choose an iPhone in Simulator. With the
`arm64-ios-simulator` libraries installed, configure the engine once.

```sh
export VCPKG_ROOT="$HOME/vcpkg"
cmake -S platform/ios -B build/ios-engine-sim -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
  -DVCPKG_TARGET_TRIPLET=arm64-ios-simulator -DVCPKG_HOST_TRIPLET=arm64-osx \
  -DVCPKG_TRIPLET=arm64-ios-simulator
```

Build and launch with one simulator running.

```sh
SDL_PREFIX="$VCPKG_ROOT/installed/arm64-ios-simulator/lib" tools/package/ios_apps.sh
xcrun simctl install booted build/ios/KestrelTempo.app
xcrun simctl launch booted com.geronimocastano.kestrelui.tempo
```

For physical devices, see [packaging](../reference/packaging.md).

## Android emulator

Use an ARM64 emulator running Android 12 or later. Set `ANDROID_HOME`,
`ANDROID_NDK_HOME` and `JAVA_HOME` for SDK 35, NDK 28.2.13676358 and JDK 21.
Install the `arm64-android` libraries. Gradle also builds SDL3 from source.
On a new checkout, download the source once and link it to the project.
Skip this step if `platform/android/app/jni/SDL` already points to SDL3.

```sh
mkdir -p third_party/cache
curl -fL https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz -o third_party/cache/SDL3.tar.gz
tar -xzf third_party/cache/SDL3.tar.gz -C third_party/cache
ln -s "$PWD/third_party/cache/SDL3-3.4.20" platform/android/app/jni/SDL
```

Build Tempo and find the emulator serial.

```sh
ANDROID_APPS="tempo:apps/tempo/tempo.kes" tools/package/android_apps.sh
adb devices
```

Replace `emulator-5554` with the serial shown by `adb devices`.

```sh
adb -s emulator-5554 install -r build/android/dist/tempo.apk
adb -s emulator-5554 shell am start -n com.geronimocastano.kestrelui.tempo/org.libsdl.app.SDLActivity
```

## Platform differences

iOS uses UIKit's tab bar, Liquid Glass controls and Metal. Android uses the
Material navigation bar and buttons through the native view bridge. The shared
layout stays in Kestrel; `kui.look` supplies the per-platform accent,
radii, control height, navigation and motion values.
