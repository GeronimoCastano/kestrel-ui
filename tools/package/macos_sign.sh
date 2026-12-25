#!/bin/bash
# Sign a macOS app, have Apple notarize it, and write its zip and disk image.
#
#   macos_sign.sh APP PACKAGE    writes PACKAGE.zip and PACKAGE.dmg
#
# MACOS_IDENTITY       a "Developer ID Application" certificate; without it the signature is ad hoc
# MACOS_ENTITLEMENTS   optional property list, for example to use Bluetooth
# MACOS_PROFILE        the app's provisioning profile, which push messages need; the signature gets its rights
# APP_MICROPHONE       when set, the app may use the microphone; MACOS_ENTITLEMENTS replaces this
# APP_CAMERA           when set, the app may use the camera; MACOS_ENTITLEMENTS replaces this
# APP_LOCATION         when set, the app may ask for the place; MACOS_ENTITLEMENTS replaces this
# MACOS_NOTARY_PROFILE a profile that `xcrun notarytool store-credentials` saved, or for a build server
# MACOS_NOTARY_KEY, MACOS_NOTARY_KEY_ID and MACOS_NOTARY_ISSUER, an App Store Connect API key (.p8 file)
set -euo pipefail
app=$1 package=$2
identity=${MACOS_IDENTITY:--}
title=$(basename "$app" .app)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

credentials=()
if [[ -n ${MACOS_NOTARY_PROFILE:-} ]]; then
    credentials=(--keychain-profile "$MACOS_NOTARY_PROFILE")
elif [[ -n ${MACOS_NOTARY_KEY:-} ]]; then
    credentials=(--key "$MACOS_NOTARY_KEY" --key-id "${MACOS_NOTARY_KEY_ID:?}")
    # An individual key has no issuer.
    [[ -z ${MACOS_NOTARY_ISSUER:-} ]] || credentials+=(--issuer "$MACOS_NOTARY_ISSUER")
fi

# Apple notarizes only code with the hardened runtime and a trusted time.
flags=(--force --options runtime --sign "$identity")
[[ $identity == - ]] || flags+=(--timestamp)
entitlements=()
allowed=''
[[ -z ${APP_MICROPHONE:-} ]] || allowed+='<key>com.apple.security.device.audio-input</key><true/>'
[[ -z ${APP_CAMERA:-} ]] || allowed+='<key>com.apple.security.device.camera</key><true/>'
[[ -z ${APP_LOCATION:-} ]] || allowed+='<key>com.apple.security.personal-information.location</key><true/>'
profile=${MACOS_PROFILE:-}
if [[ -n $profile ]]; then
    cp "$profile" "$app/Contents/embedded.provisionprofile"
    # The rights that Apple gave this app, without the wildcards for its Keychain.
    security cms -D -i "$profile" >"$work/profile.plist"
    allowed+=$(python3 - "$work/profile.plist" <<'PY'
import plistlib, sys
with open(sys.argv[1], "rb") as file:
    rights = plistlib.load(file)["Entitlements"]
rights = {key: value for key, value in rights.items() if "*" not in str(value)}
print(plistlib.dumps(rights).decode().split("<dict>", 1)[1].rsplit("</dict>", 1)[0])
PY
)
fi
if [[ -n $allowed$profile && -z ${MACOS_ENTITLEMENTS:-} ]]; then
    MACOS_ENTITLEMENTS="$work/entitlements.plist"
    printf '%s\n' "<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist version=\"1.0\"><dict>$allowed</dict></plist>" > "$MACOS_ENTITLEMENTS"
fi
[[ -z ${MACOS_ENTITLEMENTS:-} ]] || entitlements=(--entitlements "$MACOS_ENTITLEMENTS")
codesign "${flags[@]}" ${entitlements[@]+"${entitlements[@]}"} "$app"
codesign --verify --strict "$app"
if [[ ${#credentials[@]} -gt 0 ]]; then
    codesign --display --verbose=2 "$app" 2>"$work/signature"
    grep -q '^Authority=Developer ID Application' "$work/signature" || {
        echo 'Notarization needs MACOS_IDENTITY to name a "Developer ID Application" certificate.' >&2
        exit 1
    }
fi

notarize() { # file to send, file that carries the ticket
    # notarytool succeeds when Apple answers, also when the answer is no.
    xcrun notarytool submit "$1" "${credentials[@]}" --wait --output-format json >"$work/answer" || {
        cat "$work/answer" >&2
        exit 1
    }
    local id status
    id=$(plutil -extract id raw "$work/answer")
    status=$(plutil -extract status raw "$work/answer")
    if [[ $status != Accepted ]]; then
        echo "Apple did not notarize $(basename "$1"): $status" >&2
        xcrun notarytool log "$id" "${credentials[@]}" >&2 || true
        exit 1
    fi
    # The ticket lets a Mac without a network connection open the app.
    xcrun stapler staple "$2"
}

rm -f "$package.dmg" "$package.zip"
if [[ ${#credentials[@]} -gt 0 ]]; then
    ditto -c -k --keepParent "$app" "$work/app.zip"
    notarize "$work/app.zip" "$app"
fi
mkdir "$work/image"
ditto "$app" "$work/image/$(basename "$app")"
ln -s /Applications "$work/image/Applications"
hdiutil create -quiet -volname "$title" -srcfolder "$work/image" -format UDZO -ov "$work/image.dmg"
if [[ ${#credentials[@]} -gt 0 ]]; then
    codesign --force --timestamp --sign "$identity" "$work/image.dmg"
    notarize "$work/image.dmg" "$work/image.dmg"
fi
# Both packages appear only after everything passed.
ditto -c -k --keepParent "$app" "$package.zip"
mv "$work/image.dmg" "$package.dmg"
if [[ ${#credentials[@]} -gt 0 ]]; then
    spctl --assess --type execute "$app"
else
    echo "warning: this app is not notarized, so macOS blocks it after a download. See docs/site/guides/updates.md." >&2
fi
echo "built $package.dmg"
