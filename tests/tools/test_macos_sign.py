"""Signs a small app with macos_sign.sh. A stand-in xcrun plays Apple's notary service."""
import os
import plistlib
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[2] / "tools/package/macos_sign.sh"
PLIST = """<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>counter</string><key>CFBundleIdentifier</key><string>org.example.counter</string>
<key>CFBundlePackageType</key><string>APPL</string></dict></plist>"""

# Records each call. The real notarytool exits with 0 for a refused app too.
XCRUN = """#!/bin/bash
echo "xcrun $*" >>"$CALLS"
case "$1 $2" in
    "notarytool submit")
        [[ $STATUS != offline ]] || { echo 'Error: no network' >&2; exit 69; }
        printf '{"id":"42","status":"%s","message":"done"}' "$STATUS" ;;
    "notarytool log") echo 'The executable does not have the hardened runtime enabled.' ;;
    "stapler staple") [[ -e $3 ]] ;;
esac
"""
# The test has no Developer ID certificate: sign ad hoc and report the wanted authority.
CODESIGN = """#!/bin/bash
echo "codesign $*" >>"$CALLS"
if [[ " $* " == *" --display "* ]]; then echo "Authority=$AUTHORITY" >&2; exit 0; fi
args=()
while (($#)); do
    case "$1" in --sign) args+=(--sign -); shift ;; --timestamp) ;; *) args+=("$1") ;; esac
    shift
done
exec /usr/bin/codesign "${args[@]}"
"""


@unittest.skipUnless(sys.platform == "darwin", "macOS signs apps")
class MacSign(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name)
        self.app = self.temp / "My Counter.app"
        (self.app / "Contents/MacOS").mkdir(parents=True)
        (self.app / "Contents/Info.plist").write_text(PLIST)
        source = self.temp / "main.c"
        source.write_text("int main(void) { return 0; }\n")
        subprocess.run(["xcrun", "clang", str(source), "-o", str(self.app / "Contents/MacOS/counter")], check=True)
        self.package = self.temp / "counter-1.2.0-macos"
        self.calls = self.temp / "calls"
        self.calls.touch()

    def sign(self, status="Accepted", authority="Developer ID Application: Me (TEAM)", stand_in=True, **variables):
        env = {key: value for key, value in os.environ.items() if not key.startswith("MACOS_")}
        env.update(variables, CALLS=str(self.calls), STATUS=status, AUTHORITY=authority)
        if stand_in:
            tools = self.temp / "bin"
            tools.mkdir(exist_ok=True)
            for name, text in (("xcrun", XCRUN), ("codesign", CODESIGN), ("spctl", '#!/bin/bash\necho "spctl $*" >>"$CALLS"\n')):
                (tools / name).write_text(text)
                (tools / name).chmod(0o755)
            env["PATH"] = f"{tools}:{env['PATH']}"
        return subprocess.run([str(SCRIPT), str(self.app), str(self.package)], env=env, capture_output=True, text=True)

    def packages(self):
        return sorted(path.name for path in self.temp.glob("counter-1.2.0-macos*"))

    def test_signs_without_a_certificate(self):
        result = self.sign(stand_in=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("not notarized", result.stderr)
        self.assertEqual(self.packages(), ["counter-1.2.0-macos.dmg", "counter-1.2.0-macos.zip"])
        with zipfile.ZipFile(self.package.with_name(self.package.name + ".zip")) as archive:
            self.assertIn("My Counter.app/Contents/MacOS/counter", archive.namelist())
        shown = subprocess.run(["codesign", "-dv", str(self.app)], capture_output=True, text=True).stderr
        self.assertRegex(shown, r"flags=0x\w+\([^)]*runtime")
        # The hardened runtime must not stop the program.
        subprocess.run([str(self.app / "Contents/MacOS/counter")], check=True)

    def test_an_app_that_records_may_use_the_microphone(self):
        for reason, allowed in (("", False), ("Records notes", True)):
            result = self.sign(stand_in=False, APP_MICROPHONE=reason)
            self.assertEqual(result.returncode, 0, result.stderr)
            shown = subprocess.run(["codesign", "-d", "--entitlements", "-", "--xml", str(self.app)], capture_output=True, text=True)
            self.assertEqual("com.apple.security.device.audio-input" in shown.stdout, allowed)

    def test_each_reason_gives_only_its_own_right(self):
        rights = {"APP_MICROPHONE": "com.apple.security.device.audio-input", "APP_CAMERA": "com.apple.security.device.camera",
                  "APP_LOCATION": "com.apple.security.personal-information.location"}
        for given in ((), ("APP_LOCATION",), ("APP_CAMERA",), ("APP_MICROPHONE", "APP_LOCATION")):
            result = self.sign(stand_in=False, **{name: "A reason" for name in given})
            self.assertEqual(result.returncode, 0, result.stderr)
            shown = subprocess.run(["codesign", "-d", "--entitlements", "-", "--xml", str(self.app)], capture_output=True, text=True)
            self.assertEqual({name for name, right in rights.items() if right in shown.stdout}, set(given))

    def test_a_profile_brings_its_rights(self):
        rights = {"com.apple.developer.aps-environment": "production", "com.apple.application-identifier": "TEAM.org.example.counter",
                  "keychain-access-groups": ["TEAM.*"]}
        key, certificate, profile = (self.temp / name for name in ("key.pem", "certificate.pem", "counter.provisionprofile"))
        content = self.temp / "content.plist"
        content.write_bytes(plistlib.dumps({"Name": "Counter", "Entitlements": rights}))
        # Apple signs a profile the same way.
        subprocess.run(["/usr/bin/openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=Test", "-days", "2",
                        "-keyout", str(key), "-out", str(certificate)], check=True, capture_output=True)
        subprocess.run(["/usr/bin/openssl", "smime", "-sign", "-binary", "-nodetach", "-outform", "DER", "-in", str(content),
                        "-signer", str(certificate), "-inkey", str(key), "-out", str(profile)], check=True, capture_output=True)
        result = self.sign(stand_in=False, MACOS_PROFILE=str(profile), APP_CAMERA="Scans codes")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((self.app / "Contents/embedded.provisionprofile").read_bytes(), profile.read_bytes())
        shown = subprocess.run(["codesign", "-d", "--entitlements", "-", "--xml", str(self.app)], capture_output=True).stdout
        self.assertEqual(plistlib.loads(shown), {
            "com.apple.security.device.camera": True, "com.apple.developer.aps-environment": "production",
            "com.apple.application-identifier": "TEAM.org.example.counter"})

    def test_notarizes_the_app_and_then_the_image(self):
        result = self.sign(MACOS_IDENTITY="Developer ID Application: Me (TEAM)", MACOS_NOTARY_PROFILE="release")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("not notarized", result.stderr)
        calls = self.calls.read_text().splitlines()
        self.assertIn("--options runtime", calls[0])
        self.assertIn("--timestamp", calls[0])
        steps = [line.split()[1:3] + [Path(line.split(" --")[0]).suffix] for line in calls if line.startswith("xcrun")]
        self.assertEqual(steps, [["notarytool", "submit", ".zip"], ["stapler", "staple", ".app"],
                                 ["notarytool", "submit", ".dmg"], ["stapler", "staple", ".dmg"]])
        self.assertTrue(all("--keychain-profile release" in line for line in calls if "submit" in line))
        self.assertTrue(calls[-1].startswith("spctl --assess"))

    def test_uses_an_api_key(self):
        result = self.sign(MACOS_IDENTITY="x", MACOS_NOTARY_KEY="/k ey.p8", MACOS_NOTARY_KEY_ID="ID", MACOS_NOTARY_ISSUER="ISS")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--key /k ey.p8 --key-id ID --issuer ISS --wait", self.calls.read_text())

    def test_a_refused_app_writes_no_package(self):
        result = self.sign("Invalid", MACOS_IDENTITY="x", MACOS_NOTARY_PROFILE="release")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Invalid", result.stderr)
        self.assertIn("does not have the hardened runtime", result.stderr)
        self.assertEqual(self.packages(), [])
        self.assertNotIn("stapler", self.calls.read_text())

    def test_reports_a_service_that_does_not_answer(self):
        result = self.sign("offline", MACOS_IDENTITY="x", MACOS_NOTARY_PROFILE="release")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("no network", result.stderr)
        self.assertEqual(self.packages(), [])

    def test_another_certificate_stops_before_the_upload(self):
        result = self.sign(authority="Apple Development: Me", MACOS_IDENTITY="x", MACOS_NOTARY_PROFILE="release")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Developer ID Application", result.stderr)
        self.assertNotIn("submit", self.calls.read_text())


if __name__ == "__main__":
    unittest.main()
