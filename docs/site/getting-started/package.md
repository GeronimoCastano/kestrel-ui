# Package and ship

A package should contain the application code and only the assets that app
loads. The packaging scripts build the engine for the target, run Kestrel's C
emitter and sign where the platform requires it.

| Target | Command | Result |
|---|---|---|
| macOS | `tools/package/macos_apps.sh` | local ad hoc signed Chat and Music bundles |
| Windows | `tools/package/windows_cross.sh` | executable and zip |
| Linux | `tools/package/linux_installers.sh` | AppImage and `.deb` |
| iOS | `tools/package/ios_ipa.sh` | simulator IPA or unsigned device IPA |
| Android | `tools/package/android_apps.sh` | APK |

The [packaging reference](../reference/packaging.md) lists the variables each script reads. `tools/package/assets.py`
lists app assets by following the app's imports; `copy_assets.sh` copies them.
The build does not ship other apps' art or fonts.

To publish in the App Store, on Google Play or in Microsoft Store, follow [App stores](../guides/stores.md).

To let installed copies update themselves to your next version, follow
[Updating your app](../guides/updates.md).

The Linux script packages programs that are already built: set `BIN` to their
folder. Set `WINDOWS_APPS`, `ANDROID_APPS`, `LINUX_APPS` or `IOS_SOURCE` to select an app. The `apps/`
directory holds Tempo, Kestrel Music and Chat. Benchmarks use the same Tempo
source as the macOS bundle.
