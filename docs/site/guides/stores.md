# App stores

`tools/package/app.sh` has a target for each store that needs a package of its own. You sign in to the store,
create the app there and fill in its page. The scripts build the file that you send.

| Store | Target | File | You need |
|---|---|---|---|
| App Store | `ios-store` | `build/ios-store/NAME-store.ipa` | An Apple developer account |
| Mac App Store | `macos-store` | `build/macos/dist/NAME-VERSION-macos-store.pkg` | An Apple developer account |
| Google Play | `android-store` | `build/android/dist/NAME.aab` | A Play Console account and your own upload key |
| Microsoft Store | `windows-store` | `build/windows/dist/NAME-windows-x64.msix` | A Partner Center account |

Use the identifier that you registered, a version such as `1.2.0`, and a higher `APP_BUILD` for each upload.

## iPhone and iPad

```sh
APP_TITLE="Counter" APP_VERSION=1.2.0 APP_BUILD=7 APP_ICON=icon.png \
IOS_IDENTITY="Apple Distribution: Ana Example (TEAM)" IOS_PROFILE=counter.mobileprovision \
    tools/package/app.sh ios-store main.kes counter com.ana.counter .
```

The icon is a square PNG of 1024 pixels without transparency. The script refuses an app that starts other programs,
has no icon or carries an example identifier, because App Store Connect refuses those too.

Install the libraries with the triplet that names iOS 16. Without it vcpkg builds them for the iOS of your Xcode, and
the app may stop on an older phone:

```sh
vcpkg install sdl3 freetype harfbuzz fribidi libunibreak sqlite3 \
    --triplet kui-arm64-ios --overlay-triplets=tools/package/triplets
```

- **Privacy manifest.** The script lists the functions for which Apple wants a reason, from what your program calls.
  Put what your app collects into a property list and name it with `APP_PRIVACY`.
- **Devices.** SDL brings code for the camera, the microphone and Bluetooth into the app. If you set no sentence for
  one of them, the script writes that your app does not use it.
- **Rotation.** `APP_ORIENTATION` is `portrait`, `landscape` or `any` for a phone. On an iPad the window takes each
  side and size.

With an App Store Connect API key, Apple checks the app before you send it. `STORE_UPLOAD=1` sends it:

```sh
export STORE_KEY=AuthKey_ABC.p8 STORE_KEY_ID=ABC STORE_ISSUER=1234-5678
```

## Mac App Store

The store takes apps that run in a sandbox. Yours may use the network, print, and open the files that someone picks.
Try it there first. This needs no certificate:

```sh
MACOS_IDENTITY=- tools/package/app.sh macos-store main.kes counter com.ana.counter .
```

Then sign it for the store:

```sh
APP_CATEGORY=public.app-category.utilities APP_ICON=icon.icns \
MACOS_IDENTITY="Apple Distribution: Ana Example (TEAM)" \
MACOS_INSTALLER="3rd Party Mac Developer Installer: Ana Example (TEAM)" \
MACOS_PROFILE=counter.provisionprofile \
    tools/package/app.sh macos-store main.kes counter com.ana.counter .
```

`MACOS_ENTITLEMENTS` adds rights such as `com.apple.security.device.bluetooth`. For a download from your own page,
use the `macos` target and [have Apple notarize it](updates.md#sign-and-notarize-the-mac-app).

## Google Play

```sh
APP_TITLE="Counter" APP_VERSION=1.2.0 APP_BUILD=7 APP_ICON=icon.png \
ANDROID_KEYSTORE="$HOME/keys/upload.jks" ANDROID_KEY_ALIAS=upload \
    tools/package/app.sh android-store main.kes counter com.ana.counter .
```

Set `ANDROID_KEYSTORE_PASSWORD` in the environment, not in a file of your project. Beside the bundle you get an APK of
the same build to try on a phone. The script refuses a bundle whose libraries do not fit devices with 16 KB pages.

Google raises the Android version that an app has to target each August. `targetSdk` in
`platform/android/app/build.gradle` holds it. Compare it with
[Google's list](https://developer.android.com/google/play/requirements/target-sdk) before you send an app.

## Microsoft Store

Partner Center shows three names under Product identity:

```sh
WINDOWS_STORE_NAME="123Ana.Counter" WINDOWS_STORE_PUBLISHER="CN=ABCD-1234" WINDOWS_STORE_PUBLISHER_NAME="Ana Example" \
APP_PICTURE=icon.png APP_VERSION=1.2.0 \
    tools/package/app.sh windows-store main.kes counter com.ana.counter .
```

Microsoft signs the package. The store takes no version that starts with `0`. People and
[AI agents](agents.md) can start the installed app as `counter` in a terminal.

For an installer on your own page, sign the files or Windows warns people about them. `WINDOWS_SIGN` holds the command
that signs one file:

```sh
WINDOWS_SIGN='osslsigncode-sign.sh' tools/package/app.sh windows main.kes counter com.ana.counter .
```

## Linux

The `linux` target writes a description for GNOME Software and Discover into the `.deb`, the AppImage and the archive.
`APP_SUMMARY`, `APP_DESCRIPTION`, `APP_LICENSE`, `APP_DEVELOPER`, `APP_HOMEPAGE` and `APP_SCREENSHOTS` fill it.
Flathub builds an app from a manifest that you write, and has
[rules of its own](https://docs.flathub.org/docs/for-app-authors/requirements).

## Before you send it

- Start the packaged app once on a real device of each system. A simulator does not check signatures or permissions.
- Test it without a network and with a first start on an empty device.
- Write the privacy answers of the store from what your app sends, including what a service such as Firebase collects.
