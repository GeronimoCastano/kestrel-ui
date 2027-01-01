"""Prepares small apps for the stores. Stand-ins play Apple's certificates and App Store Connect."""
import base64
import hashlib
import os
import plistlib
import re
import struct
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as xml
import zipfile
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[2] / "tools/package"
PREFIXES = ("APP_", "IOS_", "MACOS_", "STORE_", "WINDOWS_", "ANDROID_")

# Signs ad hoc, and records what it was asked for.
CODESIGN = """#!/bin/bash
echo "codesign $*" >>"$CALLS"
args=()
while (($#)); do
    case "$1" in
        --sign) args+=(--sign -); shift ;; --timestamp) ;;
        --entitlements) cp "$2" "$CALLS.rights"; shift ;; *) args+=("$1") ;;
    esac
    shift
done
exec /usr/bin/codesign "${args[@]}"
"""
XCRUN = """#!/bin/bash
[[ $1 == altool ]] || exec /usr/bin/xcrun "$@"
echo "xcrun $*" >>"$CALLS"
"""
# A profile is signed by Apple. Here it is a plain property list.
SECURITY = """#!/bin/bash
cat "${@: -1}"
"""
PRODUCTBUILD = """#!/bin/bash
echo "productbuild $*" >>"$CALLS"
touch "${@: -1}"
"""


class Case(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name)
        self.calls = self.temp / "calls"
        self.calls.touch()

    def run_tool(self, tool, *words, **variables):
        env = {key: value for key, value in os.environ.items() if not key.startswith(PREFIXES)}
        env.update(variables, CALLS=str(self.calls), PATH=f"{self.temp / 'bin'}:{os.environ['PATH']}")
        program = [sys.executable, str(TOOLS / tool)] if tool.endswith(".py") else ["bash", str(TOOLS / tool)]
        return subprocess.run([*program, *map(str, words)], env=env, capture_output=True, text=True)

    def refused(self, result, text):
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertIn(text, result.stderr)

    def passed(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def stand_ins(self):
        (self.temp / "bin").mkdir()
        for name, text in (("codesign", CODESIGN), ("xcrun", XCRUN), ("security", SECURITY), ("productbuild", PRODUCTBUILD)):
            path = self.temp / "bin" / name
            path.write_text(text)
            path.chmod(0o755)


@unittest.skipUnless(sys.platform == "darwin", "macOS builds apps for Apple's systems")
class AppStore(Case):
    def setUp(self):
        super().setUp()
        self.app = self.temp / "counter.app"
        self.app.mkdir()

    def build(self, source="int main(void) { return 0; }\n", sdk="iphoneos", **variables):
        (self.temp / "main.m").write_text(source)
        subprocess.run(["/usr/bin/xcrun", "--sdk", sdk, "clang", "-arch", "arm64", "-fobjc-arc", "-fmodules",
                        str(self.temp / "main.m"), "-o", str(self.app / "counter")], check=True, capture_output=True)
        settings = {"IOS_NAME": "counter", "IOS_BUNDLE": "com.ana.counter"} | variables
        made = self.run_tool("ios_bundle.py", "plist", self.app, sdk, **settings)
        if made.returncode:
            return made
        return self.run_tool("ios_bundle.py", "privacy", self.app, **settings)

    def info(self):
        return plistlib.loads((self.app / "Info.plist").read_bytes())

    def privacy(self):
        return plistlib.loads((self.app / "PrivacyInfo.xcprivacy").read_bytes())

    def test_an_app_says_what_it_is(self):
        self.passed(self.build(APP_TITLE="My Counter", APP_VERSION="1.4.0-beta.2", APP_BUILD="7"))
        info = self.info()
        self.assertEqual((info["CFBundleDisplayName"], info["CFBundleShortVersionString"], info["CFBundleVersion"]),
                         ("My Counter", "1.4.0", "7"))
        self.assertEqual(info["UISupportedInterfaceOrientations"], ["UIInterfaceOrientationPortrait"])
        self.assertEqual(len(info["UISupportedInterfaceOrientations~ipad"]), 4)
        self.assertRegex(info["DTSDKName"], r"^iphoneos\d")
        self.refused(self.build(APP_ORIENTATION="sideways"), "portrait, landscape or any")
        self.refused(self.build(APP_VERSION="next"), "numbers such as 1.2.0")

    def test_the_privacy_manifest_lists_what_the_program_calls(self):
        self.passed(self.build())
        self.assertEqual(self.privacy()["NSPrivacyAccessedAPITypes"], [])
        extra = self.temp / "extra.plist"
        extra.write_bytes(plistlib.dumps({"NSPrivacyTracking": False, "NSPrivacyCollectedDataTypes": [{"a": "b"}]}))
        self.passed(self.build("""@import Foundation;
#include <sys/stat.h>
int main(void) { struct stat s; [NSUserDefaults standardUserDefaults]; return stat("/", &s); }""", APP_PRIVACY=str(extra)))
        kinds = {entry["NSPrivacyAccessedAPIType"].removeprefix("NSPrivacyAccessedAPICategory")
                 for entry in self.privacy()["NSPrivacyAccessedAPITypes"]}
        self.assertEqual(kinds, {"FileTimestamp", "UserDefaults"})
        self.assertEqual(self.privacy()["NSPrivacyCollectedDataTypes"], [{"a": "b"}])

    def test_a_device_that_the_program_names_has_a_reason(self):
        source = "@import AVFoundation;\nint main(void) { return [AVCaptureDevice class] == nil; }"
        self.passed(self.build(source, APP_TITLE="Tally"))
        self.assertEqual(self.info()["NSCameraUsageDescription"], "Tally does not use the camera.")
        self.assertNotIn("NSBluetoothAlwaysUsageDescription", self.info())

    def test_an_app_that_the_store_refuses_is_named(self):
        self.build("#include <unistd.h>\nint main(void) { return execl(\"/bin/ls\", \"ls\", (char *)0); }",
                   IOS_BUNDLE="org.example.counter")
        result = self.run_tool("ios_bundle.py", "check", self.app)
        for text in ("starts other programs: execl", "has no icon", "identifier is an example"):
            self.refused(result, text)

    def test_an_icon_is_square_and_opaque(self):
        self.build()
        for size, alpha, problem in (((512, 512), False, "1024 pixels"), ((1024, 900), False, "square"), ((1024, 1024), True, "transparency")):
            path = self.temp / "icon.png"
            path.write_bytes(picture(*size, alpha))
            self.refused(self.run_tool("ios_bundle.py", "assets", self.app, "iphoneos", path), problem)

    def test_an_app_opens_in_its_own_colour(self):
        self.build()
        self.passed(self.run_tool("ios_bundle.py", "assets", self.app, "iphoneos"))
        self.assertEqual(self.info()["UILaunchScreen"], {})
        self.refused(self.run_tool("ios_bundle.py", "assets", self.app, "iphoneos", APP_LAUNCH_COLOR="blue"), "six hex digits")
        self.passed(self.run_tool("ios_bundle.py", "assets", self.app, "iphoneos", APP_LAUNCH_COLOR="FFFFFF, 101010"))
        self.assertEqual(self.info()["UILaunchScreen"], {"UIColorName": "LaunchColor"})
        made = subprocess.run(["/usr/bin/xcrun", "assetutil", "--info", str(self.app / "Assets.car")], check=True, capture_output=True, text=True)
        self.assertEqual(made.stdout.count('"Name" : "LaunchColor"'), 2)
        self.refused(self.run_tool("ios_bundle.py", "check", self.app), "has no icon")

    def profile(self, bundle, **changes):
        path = self.temp / "profile"
        path.write_bytes(plistlib.dumps({"Entitlements": {
            "application-identifier": f"TEAM.{bundle}", "com.apple.application-identifier": f"TEAM.{bundle}",
            "keychain-access-groups": ["TEAM.*"]}} | changes))
        return str(path)

    def store(self, profile, **variables):
        return self.run_tool("ios_store.sh", self.app, IOS_IDENTITY="Apple Distribution: Ana", IOS_PROFILE=profile, **variables)

    def test_an_iphone_app_is_signed_with_the_rights_of_its_profile(self):
        self.stand_ins()
        self.build()
        self.refused(self.store(self.profile("com.ana.counter")), "has no icon")
        (self.app / "Assets.car").touch()
        self.refused(self.store(self.profile("com.ana.other")), "belongs to com.ana.other")
        self.refused(self.store(self.profile("com.ana.counter", ProvisionedDevices=["phone"])), "development or testing")
        key = {"STORE_KEY": "key.p8", "STORE_KEY_ID": "K", "STORE_ISSUER": "I"}
        self.passed(self.store(self.profile("com.ana.*"), **key))
        self.assertIn("--validate-app", self.calls.read_text())
        self.assertNotIn("--upload-app", self.calls.read_text())
        rights = plistlib.loads(Path(f"{self.calls}.rights").read_bytes())
        self.assertEqual(rights["application-identifier"], "TEAM.com.ana.counter")
        self.assertEqual(rights["keychain-access-groups"], ["TEAM.com.ana.counter"])
        with zipfile.ZipFile(self.temp / "counter-store.ipa") as package:
            self.assertIn("Payload/counter.app/embedded.mobileprovision", package.namelist())
        self.assertFalse((self.app / "embedded.mobileprovision").exists())
        self.passed(self.store(self.profile("com.ana.counter"), STORE_UPLOAD="1", **key))
        self.assertIn("--upload-app", self.calls.read_text())

    def mac(self, **info):
        app = self.temp / "Counter.app"
        (app / "Contents/MacOS").mkdir(parents=True, exist_ok=True)
        source = self.temp / "mac.c"
        source.write_text("#include <stdio.h>\nint main(int n, char **v) { return !fopen(v[1], \"w\"); }\n")
        subprocess.run(["/usr/bin/xcrun", "clang", str(source), "-o", str(app / "Contents/MacOS/counter")], check=True)
        (app / "Contents/Info.plist").write_bytes(plistlib.dumps({
            "CFBundleExecutable": "counter", "CFBundleIdentifier": "com.ana.counter", "CFBundlePackageType": "APPL"} | info))
        return app

    def test_a_mac_app_is_signed_in_a_sandbox(self):
        self.stand_ins()
        package = self.temp / "out"
        store = {"MACOS_IDENTITY": "Apple Distribution: Ana", "MACOS_INSTALLER": "Installer: Ana"}
        self.refused(self.run_tool("macos_store.sh", self.mac(), package, MACOS_PROFILE=self.profile("com.ana.counter"), **store),
                     "has no category")
        app = self.mac(LSApplicationCategoryType="public.app-category.utilities", CFBundleIconFile="icon")
        self.passed(self.run_tool("macos_store.sh", app, package, MACOS_PROFILE=self.profile("com.ana.counter"), APP_CAMERA="Scans codes", **store))
        rights = plistlib.loads(Path(f"{self.calls}.rights").read_bytes())
        self.assertTrue(rights["com.apple.security.app-sandbox"] and rights["com.apple.security.device.camera"])
        self.assertNotIn("com.apple.security.device.audio-input", rights)
        self.assertEqual(rights["com.apple.application-identifier"], "TEAM.com.ana.counter")
        self.assertTrue((self.temp / "out.pkg").exists())

    def test_a_trial_needs_no_certificate(self):
        self.stand_ins()
        self.passed(self.run_tool("macos_store.sh", self.mac(), self.temp / "out", MACOS_IDENTITY="-"))
        self.assertNotIn("productbuild", self.calls.read_text())


def picture(width, height, alpha=False):
    import zlib
    part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    line = b"\0" + (b"\x20\x60\x40\x80" if alpha else b"\x20\x60\x40") * width
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6 if alpha else 2, 0, 0, 0))
            + part(b"IDAT", zlib.compress(line * height)) + part(b"IEND", b""))


class GooglePlay(Case):
    def bundle(self, page, folder="arm64-v8a", name="com.ana.counter"):
        header = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01", 3, 183, 1, 0, 64, 0, 0, 64, 56, 1, 0, 0, 0)
        path = self.temp / "app.aab"
        with zipfile.ZipFile(path, "w") as out:
            out.writestr(f"base/lib/{folder}/libmain.so", header + struct.pack("<IIQQQQQQ", 1, 5, 0, 0, 0, 120, 120, page))
            out.writestr("base/manifest/AndroidManifest.xml", name)
        return path

    def test_a_bundle_fits_new_devices(self):
        self.passed(self.run_tool("android_check.py", self.bundle(16384)))
        self.refused(self.run_tool("android_check.py", self.bundle(4096)), "pages of 16 KB")
        self.refused(self.run_tool("android_check.py", self.bundle(16384, "armeabi-v7a")), "no 64-bit code")
        self.refused(self.run_tool("android_check.py", self.bundle(16384, name="org.example.counter")), "is an example")

    def test_the_project_targets_what_google_asks_for(self):
        app = TOOLS.parents[1] / "platform/android/app"
        gradle = (app / "build.gradle").read_text()
        target = int(re.search(r"targetSdk = (\d+)", gradle)[1])
        self.assertGreaterEqual(target, 36)
        self.assertGreaterEqual(int(re.search(r"compileSdk = (\d+)", gradle)[1]), target)
        # From 36 on, the Back key reaches SDLActivity only with this.
        manifest = xml.parse(app / "src/main/AndroidManifest.xml").find("application")
        self.assertEqual(manifest.get("{http://schemas.android.com/apk/res/android}enableOnBackInvokedCallback"), "false")


class MicrosoftStore(Case):
    NAMES = {"WINDOWS_STORE_NAME": "123Ana.Counter", "WINDOWS_STORE_PUBLISHER": "CN=ABC", "WINDOWS_STORE_PUBLISHER_NAME": "Ana & Co"}

    def pack(self, **variables):
        folder = self.temp / "app"
        (folder / "assets").mkdir(parents=True, exist_ok=True)
        (folder / "counter.exe").write_bytes(bytes(range(256)) * 600)
        (folder / "assets/a photo ñ.png").write_bytes(b"photo")
        (folder / "LICENSE").write_text("MIT")
        (self.temp / "icon.png").write_bytes(picture(256, 256))
        return self.run_tool("windows_msix.py", folder, "counter", self.temp / "counter.msix",
                             **{"APP_PICTURE": str(self.temp / "icon.png"), "APP_TITLE": "Counter"} | variables)

    def test_the_store_gets_a_whole_package(self):
        self.refused(self.pack(), "WINDOWS_STORE_PUBLISHER")
        self.refused(self.pack(APP_VERSION="0.3.0", **self.NAMES), "starts with 0")
        self.passed(self.pack(APP_VERSION="1.2.0-beta.1", APP_SCHEMES="counter", APP_FILE_TYPES="tally", **self.NAMES))
        with zipfile.ZipFile(self.temp / "counter.msix") as package:
            files = {name: package.read(name) for name in package.namelist()}
        manifest = files["AppxManifest.xml"].decode()
        about = {tag.tag.split("}")[1]: tag for tag in xml.fromstring(manifest).iter()}
        self.assertEqual(about["Identity"].get("Version"), "1.2.0.0")
        self.assertEqual(about["PublisherDisplayName"].text, "Ana & Co")
        self.assertEqual(about["ExecutionAlias"].get("Alias"), "counter.exe")
        self.assertEqual((about["Protocol"].get("Name"), about["FileType"].text), ("counter", ".tally"))
        # Windows refuses a package when one block has another hash than the map says.
        blocks = xml.fromstring(files["AppxBlockMap.xml"])
        space = "{http://schemas.microsoft.com/appx/2010/blockmap}"
        self.assertEqual(len(blocks), len(files) - 2)
        for entry in blocks:
            name = entry.get("Name").replace("\\", "/")
            data = files[name.replace(" ", "%20").replace("ñ", "%C3%B1")]
            hashes = [block.get("Hash") for block in entry.iter(space + "Block")]
            self.assertEqual(hashes, [base64.b64encode(hashlib.sha256(data[at:at + 65536]).digest()).decode()
                                      for at in range(0, len(data), 65536)], name)
        kinds = xml.fromstring(files["[Content_Types].xml"])
        known = {kind.get("Extension") for kind in kinds} | {kind.get("PartName") for kind in kinds}
        self.assertLessEqual({"exe", "png", "/LICENSE", "/AppxManifest.xml"}, known)


class LinuxStores(Case):
    def test_the_description_is_whole(self):
        words = self.temp / "about.txt"
        words.write_text("Counts <things>\nfor you.\n\nWorks offline.\n")
        text = self.passed(self.run_tool("linux_metainfo.py", APP_NAME="counter", APP_ID="com.ana.counter", APP_TITLE="Counter & more",
                                         APP_SUMMARY="Counts things.", APP_LICENSE="MIT", APP_VERSION="1.2.0", APP_HOMEPAGE="https://a.example",
                                         APP_DESCRIPTION=str(words), APP_SCREENSHOTS="https://a.example/1.png https://a.example/2.png",
                                         SOURCE_DATE_EPOCH="0"))
        about = xml.fromstring(text)
        self.assertEqual(about.findtext("id"), "com.ana.counter")
        self.assertEqual(about.findtext("summary"), "Counts things")
        self.assertEqual([p.text for p in about.find("description")], ["Counts <things> for you.", "Works offline."])
        self.assertEqual(about.findtext("launchable"), "counter.desktop")
        self.assertEqual(len(about.findall("screenshots/screenshot")), 2)
        self.assertEqual(about.find("releases/release").attrib, {"version": "1.2.0", "date": "1970-01-01"})


if __name__ == "__main__":
    unittest.main()
