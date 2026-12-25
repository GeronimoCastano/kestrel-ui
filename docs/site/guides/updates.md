# Updating your app

An app that you ship outside an app store can look for new versions of itself,
download one and restart as the new version. You add one argument to `run` and
sign each release with one command.

## Turn it on

Make a signing key once:

```sh
python3 tools/package/release.py key
```

The command saves the private key in `~/.config/kestrel-ui/update-key` and prints
the public key. Signing uses [Monocypher](https://monocypher.org) and needs Clang, as
Kestrel does. Back up the private key and keep it out of your repository.
Installed copies accept updates signed with that key alone, so losing it means
your users have to download the next version by hand.

Import `fromGitHub` from `kui.updates`. Pass it to `run` with your repository and
the public key:

```kestrel
run("Counter", 320, 180, Counter(), view,
    updates = fromGitHub("me/counter", key = "9f1c…"))?
```

The app now has **Check for Updates…** in its menu. It also looks once a day and
asks before it downloads anything. When the new version is ready, people choose
between relaunching and installing it when they quit.

| Platform | Where the menu item goes |
|---|---|
| macOS | the application menu, under About |
| Windows | the Help menu, with an About item |
| Linux | no menu bar: add a button, as shown below |

Pass `windowsMenu = false` to `run` to keep these items, and **Settings…**, out of the
Windows menu bar. An app with no menus of its own then has no bar there. Add the button
shown below.

iPhone and Android apps update through their stores, so they ignore the
argument.

## Publish a version

Package the app on each platform with the same `APP_VERSION` and the same
identifier. Collect the results in one empty folder:

```sh
export APP_VERSION=1.2.0
tools/package/app.sh macos main.kes counter com.example.counter .
mkdir -p release && cp build/macos/dist/counter-1.2.0-macos.* release/
```

Then sign and publish the folder:

```sh
python3 tools/package/release.py github release me/counter --notes notes.txt
```

The command writes `release/update.json` and creates the GitHub release with
`gh`. A version with a suffix, such as `1.3.0-beta.1`, becomes a pre-release,
and GitHub does not offer those as the latest version.

`release.py` stops if the packages hold different versions or identifiers. It
warns you when the app inside a package does not contain your public key.

On a build server, put the contents of the key file in the `KUI_UPDATE_KEY`
secret.

## Closed-source apps

Your source code can stay private. You have two choices:

- Publish to a public GitHub repository that holds releases and no code.
- Use your own web server or storage bucket. Sign the folder with
  `release.py sign release`, upload its files to one place, and point the app at
  `update.json`:

```kestrel
run("Counter", 320, 180, Counter(), view,
    updates = fromUrl("https://downloads.example.com/counter/update.json", key = "9f1c…"))?
```

Upload `update.json` last. Installed copies then see the new version after its
files are in place.

## Add it to Settings or About

`ui.updates` holds the running version and the state of the update. `check()`,
`install()` and `switchAutomatic()` return messages for your own controls. This
app opens its settings with Command+Comma on a Mac and Ctrl+Comma elsewhere:

```kestrel
--8<-- "examples/updates/settings.kes"
```

To draw the whole update yourself, pass `prompt = false` to `fromGitHub` or
`fromUrl`. No dialog opens then. Show `newVersion` and `notes` while `status` is
`Available`, `progress` while it is `Downloading`, and `problem` when it is
`Failed`.

## What the app replaces

| Installed from | What happens |
|---|---|
| macOS `.zip` or `.dmg` | The app replaces its bundle after it closes. |
| Windows installer | The new installer runs without windows after the app closes. |
| Linux AppImage or `.tar.gz` | The app replaces its file or folder after it closes. |
| `.deb`, a Windows `.zip`, or a folder the user cannot write to | The app offers the new version and opens your download page. |
| Mac App Store, Flatpak, Snap | The store updates the app, so the menu item is absent. |

A Mac app can replace itself after its user moves it to the Applications folder.
Until then macOS runs it from the disk image or a read-only copy, so the app
opens your download page instead.

Windows SmartScreen warns about an unsigned installer the first time someone
downloads it from a browser.

## Sign and notarize the Mac app

macOS blocks a downloaded app until Apple has checked it. Apple calls the check
notarization. You need a paid Apple Developer account and a "Developer ID
Application" certificate in your keychain.

Save your Apple login for the tool once. It asks for an app-specific password,
which you create at [account.apple.com](https://account.apple.com):

```sh
xcrun notarytool store-credentials counter --apple-id you@example.com --team-id TEAMID
```

Then name the certificate and the saved login when you package:

```sh
export MACOS_IDENTITY="Developer ID Application: Your Name (TEAMID)"
export MACOS_NOTARY_PROFILE=counter
tools/package/app.sh macos main.kes counter com.example.counter .
```

The script signs the app, sends it to Apple, waits for the answer and attaches
the ticket to the app and the disk image. If Apple refuses, the script prints
Apple's log and stops.

A build server has no keychain login. Give it an App Store Connect API key with
`MACOS_NOTARY_KEY` (the path of the `.p8` file), `MACOS_NOTARY_KEY_ID` and
`MACOS_NOTARY_ISSUER`.

An app that uses the camera, the microphone or another protected feature needs a
property list of entitlements. Pass its path in `MACOS_ENTITLEMENTS`.

## How releases are checked

`update.json` lists each package with its size and SHA-512 hash, and carries an
Ed25519 signature over that list. Before the app shows a version, it checks the
signature, the app identifier and that the version is newer. It checks the hash
before it unpacks the download, and on macOS the bundle's code signature and
oldest supported system too. A server that someone else controls can hold back
an update. It cannot make your app install different code.

A check downloads `update.json`. The app adds nothing about the user to that
request; your server sees what it sees for any download.

## Try it before you publish

A development build has no version, so its menu item tells you to package the
app. To test the real thing, package version 1.0.0 with
`fromUrl("http://127.0.0.1:8000/update.json", …)`, then package 1.1.0, sign its
folder and serve it:

```sh
python3 -m http.server --directory release
```

`make test.updates` runs this sequence for the framework on macOS and Linux.
