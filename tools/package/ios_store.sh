#!/bin/bash
# Sign an iPhone and iPad app for the App Store, and send it to App Store Connect.
#
#   ios_store.sh APP    writes APP's folder/NAME-store.ipa from the device build of ios_ipa.sh
#
# IOS_IDENTITY     an "Apple Distribution" certificate
# IOS_PROFILE      the app's App Store provisioning profile (.mobileprovision)
# STORE_KEY, STORE_KEY_ID and STORE_ISSUER, an App Store Connect API key (.p8 file), let Apple check the app
# STORE_UPLOAD     1 also sends it. App Store Connect then offers it in TestFlight and for review
set -euo pipefail
app=$1
here=$(cd "$(dirname "$0")" && pwd)
: "${IOS_IDENTITY:?names your \"Apple Distribution\" certificate}" "${IOS_PROFILE:?is the App Store provisioning profile of the app}"
python3 "$here/ios_bundle.py" check "$app"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
name=$(basename "$app" .app)
mkdir "$work/Payload"
ditto "$app" "$work/Payload/$name.app"
app="$work/Payload/$name.app"
cp "$IOS_PROFILE" "$app/embedded.mobileprovision"
security cms -D -i "$IOS_PROFILE" >"$work/profile.plist"
# The signature gets the rights that Apple gave this app, and the profile has to be its own.
python3 - "$work/profile.plist" "$app/Info.plist" "$work/entitlements.plist" <<'PY'
import plistlib, sys
profile, info = (plistlib.load(open(path, "rb")) for path in sys.argv[1:3])
rights, bundle = profile["Entitlements"], info["CFBundleIdentifier"]
if profile.get("ProvisionedDevices") or profile.get("ProvisionsAllDevices") or rights.get("get-task-allow"):
    sys.exit("IOS_PROFILE is for development or testing. Make an App Store profile at developer.apple.com.")
team, _, allowed = rights["application-identifier"].partition(".")
if allowed != bundle and not (allowed.endswith("*") and bundle.startswith(allowed[:-1])):
    sys.exit(f"IOS_PROFILE belongs to {allowed}, and the app is {bundle}")
rights["application-identifier"] = f"{team}.{bundle}"
# A group with a wildcard means every app of the team. This app keeps to its own.
if "keychain-access-groups" in rights:
    rights["keychain-access-groups"] = [f"{team}.{bundle}"]
with open(sys.argv[3], "wb") as out:
    plistlib.dump(rights, out)
PY
codesign --force --timestamp --sign "$IOS_IDENTITY" --entitlements "$work/entitlements.plist" "$app"
codesign --verify --strict "$app"
package="$(cd "$(dirname "$1")" && pwd)/$name-store.ipa"
rm -f "$package"
(cd "$work" && zip -qry "$package" Payload)
echo "built $package"
if [[ -n ${STORE_KEY:-} ]]; then
    key=(--p8-file-path "$STORE_KEY" --api-key "${STORE_KEY_ID:?}" --api-issuer "${STORE_ISSUER:?}")
    xcrun altool --validate-app -f "$package" "${key[@]}"
    if [[ ${STORE_UPLOAD:-} == 1 ]]; then xcrun altool --upload-app -f "$package" "${key[@]}"; fi
fi
