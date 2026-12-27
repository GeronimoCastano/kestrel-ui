#!/bin/bash
# Sign a macOS app for the Mac App Store, and send it to App Store Connect.
#
#   macos_store.sh APP PACKAGE    writes PACKAGE.pkg from an app of macos_app.sh
#
# MACOS_IDENTITY       an "Apple Distribution" certificate
# MACOS_INSTALLER      a "Mac Installer Distribution" certificate, which signs the package
# MACOS_PROFILE        the app's Mac App Store provisioning profile
# MACOS_ENTITLEMENTS   optional property list with more rights, for example com.apple.security.device.bluetooth
# APP_CATEGORY         the app's place in the store, such as public.app-category.utilities
# STORE_KEY, STORE_KEY_ID and STORE_ISSUER, an App Store Connect API key (.p8 file), let Apple check the package
# STORE_UPLOAD         1 also sends it
#
# The store takes only apps in a sandbox. This one may use the network, print, and open the files that the person
# picks. Set MACOS_IDENTITY to - to try the app in that sandbox without a certificate: no package is made then.
set -euo pipefail
app=$1 package=$2
: "${MACOS_IDENTITY:?names your \"Apple Distribution\" certificate, or is - for a trial}"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
if [[ $MACOS_IDENTITY != - ]]; then
    : "${MACOS_INSTALLER:?names your \"Mac Installer Distribution\" certificate}" "${MACOS_PROFILE:?is the Mac App Store provisioning profile}"
    cp "$MACOS_PROFILE" "$app/Contents/embedded.provisionprofile"
    security cms -D -i "$MACOS_PROFILE" >"$work/profile.plist"
fi
python3 - "$app/Contents/Info.plist" "$work" <<'PY'
import os, plistlib, sys
from pathlib import Path
info, work = plistlib.loads(Path(sys.argv[1]).read_bytes()), Path(sys.argv[2])
rights = {"com.apple.security." + key: True for key in ("app-sandbox", "network.client", "print", "files.user-selected.read-write")}
for name, key in (("APP_MICROPHONE", "device.audio-input"), ("APP_CAMERA", "device.camera"),
                  ("APP_LOCATION", "personal-information.location")):
    if os.environ.get(name):
        rights["com.apple.security." + key] = True
if os.environ.get("MACOS_ENTITLEMENTS"):
    rights.update(plistlib.loads(Path(os.environ["MACOS_ENTITLEMENTS"]).read_bytes()))
if (work / "profile.plist").exists():
    problems = []
    if not info.get("LSApplicationCategoryType"):
        problems.append("it has no category. Set APP_CATEGORY, for example to public.app-category.utilities")
    if not info.get("CFBundleIconFile"):
        problems.append("it has no icon. Set APP_ICON to an .icns file with a picture of 1024 pixels")
    given = plistlib.loads((work / "profile.plist").read_bytes())["Entitlements"]
    team, _, allowed = given["com.apple.application-identifier"].partition(".")
    bundle = info["CFBundleIdentifier"]
    if allowed != bundle and not (allowed.endswith("*") and bundle.startswith(allowed[:-1])):
        problems.append(f"MACOS_PROFILE belongs to {allowed}, and the app is {bundle}")
    if problems:
        sys.exit("The app is not ready for the Mac App Store:\n" + "\n".join(f"  - {line}" for line in problems))
    rights.update({key: value for key, value in given.items() if "*" not in str(value)})
    rights["com.apple.application-identifier"] = f"{team}.{bundle}"
(work / "entitlements.plist").write_bytes(plistlib.dumps(rights))
PY
stamp=(--timestamp)
[[ $MACOS_IDENTITY != - ]] || stamp=()
codesign --force --options runtime ${stamp[@]+"${stamp[@]}"} --sign "$MACOS_IDENTITY" --entitlements "$work/entitlements.plist" "$app"
codesign --verify --strict "$app"
if [[ $MACOS_IDENTITY == - ]]; then
    echo "signed $app for a trial in the sandbox"
    exit 0
fi
rm -f "$package.pkg"
productbuild --component "$app" /Applications --sign "$MACOS_INSTALLER" "$package.pkg"
echo "built $package.pkg"
if [[ -n ${STORE_KEY:-} ]]; then
    key=(--p8-file-path "$STORE_KEY" --api-key "${STORE_KEY_ID:?}" --api-issuer "${STORE_ISSUER:?}")
    xcrun altool --validate-app -f "$package.pkg" "${key[@]}"
    if [[ ${STORE_UPLOAD:-} == 1 ]]; then xcrun altool --upload-app -f "$package.pkg" "${key[@]}"; fi
fi
