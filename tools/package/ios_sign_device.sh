#!/bin/bash
# Signs an iphoneos .app from ios_ipa.sh (IOS_PLATFORM=device) for a development team so it
# installs on a registered iPhone or iPad. Xcode makes the provisioning profile: a stub project
# with the same bundle ID is built once with automatic signing, which registers the App ID and
# any connected device the team does not have yet, then its profile and entitlements are applied to the real bundle.
#
#   tools/package/ios_sign_device.sh build/motion-device/Motion.app GeronimoCastano.motion TEAMID
#
# A personal (free) team's profile lasts seven days and allows three apps per device.
set -euo pipefail
cd "$(dirname "$0")/../.."
app=${1:?app bundle}
bundle=${2:?bundle identifier}
team=${3:?team identifier}
work=build/ios-sign/$bundle
mkdir -p "$work/Stub"
cat > "$work/Stub/main.swift" <<'SWIFT'
import UIKit
UIApplicationMain(CommandLine.argc, CommandLine.unsafeArgv, nil, nil)
SWIFT
# Apple gives an app an address for push messages only when its App ID has that right. A free team cannot have it.
rights=
if nm "$app/$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$app/Info.plist")" | grep -q ' _kk_push_open$'; then
    rights='    entitlements: {path: Stub.entitlements, properties: {aps-environment: development}}'
fi
cat > "$work/project.yml" <<YAML
name: Stub
targets:
  Stub:
    type: application
    platform: iOS
    deploymentTarget: "16.0"
    sources: [Stub]
    settings:
      PRODUCT_BUNDLE_IDENTIFIER: $bundle
      DEVELOPMENT_TEAM: $team
      CODE_SIGN_STYLE: Automatic
      GENERATE_INFOPLIST_FILE: YES
      TARGETED_DEVICE_FAMILY: "1,2"
$rights
YAML
(cd "$work" && xcodegen generate --quiet)
xcodebuild -project "$work/Stub.xcodeproj" -scheme Stub -configuration Release -sdk iphoneos \
    -derivedDataPath "$work/derived" -allowProvisioningUpdates -allowProvisioningDeviceRegistration build > "$work/build.log" 2>&1 \
    || { tail -20 "$work/build.log"; exit 1; }
stub="$work/derived/Build/Products/Release-iphoneos/Stub.app"
cp "$stub/embedded.mobileprovision" "$app/embedded.mobileprovision"
security cms -D -i "$app/embedded.mobileprovision" > "$work/profile.plist"
/usr/libexec/PlistBuddy -x -c 'Print :Entitlements' "$work/profile.plist" > "$work/entitlements.plist"
identity=$(security find-identity -v -p codesigning | awk -v t="($team)" '/Apple Development/ {print $2; exit}')
if [ -z "$identity" ]; then
    identity=$(security find-identity -v -p codesigning | awk '/Apple Development/ {print $2; exit}')
fi
/usr/libexec/PlistBuddy -c "Set :CFBundleIdentifier $bundle" "$app/Info.plist"
find "$app" -name '*.dylib' -o -name '*.framework' | while read -r nested; do
    codesign --force --sign "$identity" --timestamp=none "$nested"
done
codesign --force --sign "$identity" --entitlements "$work/entitlements.plist" --timestamp=none "$app"
codesign --verify --strict "$app"
echo "signed $app as $bundle for team $team"
