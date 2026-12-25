"""What packaging tells each system about the links and files an app opens."""
import json
import os
import plistlib
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ElementTree
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[2] / "tools" / "package"


class Associations(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name)

    def run_tool(self, *words, script="associations.py", **settings):
        clean = {key: value for key, value in os.environ.items() if not key.startswith("APP_")}
        return subprocess.run([sys.executable, TOOLS / script, *map(str, words)], capture_output=True, text=True,
                              env={**clean, "APP_NAME": "counter", "APP_TITLE": "Counter & Co", **settings})

    def plist(self, kind="plist", **settings):
        path = self.root / "Info.plist"
        path.write_bytes(plistlib.dumps({"CFBundleIdentifier": "org.example.counter"}))
        result = self.run_tool(kind, path, **settings)
        self.assertEqual(result.returncode, 0, result.stderr)
        return plistlib.loads(path.read_bytes())

    def test_plist_names_links_and_files(self):
        extra = self.root / "extra.plist"
        extra.write_bytes(plistlib.dumps({"NSCameraUsageDescription": "Scans codes"}))
        info = self.plist(APP_SCHEMES="counter count", APP_FILE_TYPES="md tally", APP_PLIST=str(extra))
        self.assertEqual(info["CFBundleURLTypes"][0]["CFBundleURLSchemes"], ["counter", "count"])
        ranks = {kind["CFBundleTypeExtensions"][0]: kind["LSHandlerRank"] for kind in info["CFBundleDocumentTypes"]}
        self.assertEqual(ranks, {"md": "Alternate", "tally": "Owner"})
        self.assertEqual(info["NSCameraUsageDescription"], "Scans codes")
        self.assertNotIn("CFBundleDocumentTypes", self.plist("ios-plist", APP_SCHEMES="counter", APP_FILE_TYPES="md"))
        self.assertEqual(self.plist(), {"CFBundleIdentifier": "org.example.counter"})

    def test_linux_entry_and_new_types(self):
        settings = {"APP_SCHEMES": "counter", "APP_FILE_TYPES": "md tally"}
        self.assertEqual(self.run_tool("desktop", **settings).stdout,
                         "MimeType=x-scheme-handler/counter;text/markdown;application/x-counter-tally;\n")
        root = ElementTree.fromstring(self.run_tool("mime", **settings).stdout)
        space = "{http://www.freedesktop.org/standards/shared-mime-info}"
        self.assertEqual([glob.get("pattern") for glob in root.iter(space + "glob")], ["*.tally"])
        self.assertEqual(self.run_tool("desktop").stdout, "")
        self.assertEqual(self.run_tool("mime", APP_FILE_TYPES="md").stdout, "")

    def test_windows_macros_exist_without_any(self):
        # Only what the app writes itself, for notifications and opening at login, is left to remove.
        register, unregister = self.run_tool("nsis", APP_ID="org.example.counter").stdout.split("!macro UNREGISTER\n")
        self.assertEqual(register, "!macro REGISTER\n!macroend\n")
        self.assertEqual([line.strip() for line in unregister.splitlines()], [
            'DeleteRegKey HKCU "Software\\Classes\\AppUserModelId\\org.example.counter"',
            'DeleteRegKey HKCU "Software\\Classes\\kui-ba64ae0309b2469b"',
            'DeleteRegValue HKCU "Software\\Microsoft\\Windows\\CurrentVersion\\Run" "org.example.counter"',
            'DeleteRegValue HKCU "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run" "org.example.counter"',
            "!macroend"])

    def test_android_manifest(self):
        root = ElementTree.fromstring(self.run_tool("android", APP_SCHEMES="counter").stdout)
        space = "{http://schemas.android.com/apk/res/android}"
        self.assertEqual([data.get(space + "scheme") for data in root.iter("data")], ["counter"])

    def test_microphone_gives_its_reason(self):
        reason = "Counter & Co records your notes"
        self.assertEqual(self.plist(APP_MICROPHONE=reason)["NSMicrophoneUsageDescription"], reason)
        self.assertEqual(self.plist("ios-plist", APP_MICROPHONE=reason)["NSMicrophoneUsageDescription"], reason)
        space = "{http://schemas.android.com/apk/res/android}"
        asked = ElementTree.fromstring(self.run_tool("android", APP_MICROPHONE=reason).stdout)
        self.assertEqual([p.get(space + "name") for p in asked.iter("uses-permission")], ["android.permission.RECORD_AUDIO"])
        self.assertEqual(list(ElementTree.fromstring(self.run_tool("android").stdout).iter("uses-permission")), [])

    def test_location_gives_its_reason(self):
        reason = "Shows shops near you"
        self.assertEqual(self.plist(APP_LOCATION=reason)["NSLocationUsageDescription"], reason)
        self.assertEqual(self.plist("ios-plist", APP_LOCATION=reason)["NSLocationWhenInUseUsageDescription"], reason)
        space = "{http://schemas.android.com/apk/res/android}"
        asked = ElementTree.fromstring(self.run_tool("android", APP_LOCATION=reason).stdout)
        self.assertEqual([p.get(space + "name") for p in asked.iter("uses-permission")],
                         ["android.permission.ACCESS_COARSE_LOCATION", "android.permission.ACCESS_FINE_LOCATION"])
        # A store must not hide the app from a device without GPS.
        self.assertEqual({f.get(space + "required") for f in asked.iter("uses-feature")}, {"false"})

    def test_the_camera_gives_its_reason(self):
        for kind in ("plist", "ios-plist"):
            self.assertEqual(self.plist(kind, APP_CAMERA="Scans tickets")["NSCameraUsageDescription"], "Scans tickets")
            self.assertNotIn("NSCameraUsageDescription", self.plist(kind))
        space = "{http://schemas.android.com/apk/res/android}"
        asked = ElementTree.fromstring(self.run_tool("android", APP_CAMERA="Scans tickets").stdout)
        self.assertEqual([p.get(space + "name") for p in asked.iter("uses-permission")], ["android.permission.CAMERA"])
        # A store must not hide the app from a device without a camera on the back.
        self.assertEqual({f.get(space + "required") for f in asked.iter("uses-feature")}, {"false"})

    def test_unlocking_gives_its_reason(self):
        self.assertEqual(self.plist("ios-plist", APP_UNLOCK="Opens your diary")["NSFaceIDUsageDescription"], "Opens your diary")
        self.assertIn("android.permission.USE_BIOMETRIC", self.run_tool("android", APP_UNLOCK="Opens your diary").stdout)
        self.assertNotIn("USE_BIOMETRIC", self.run_tool("android").stdout)

    def test_sound_behind_other_apps(self):
        self.assertEqual(self.plist("ios-plist", APP_PLAYS_ON="1")["UIBackgroundModes"], ["audio"])
        self.assertNotIn("UIBackgroundModes", self.plist(APP_PLAYS_ON="1"))
        self.assertNotIn("UIBackgroundModes", self.plist("ios-plist"))
        space = "{http://schemas.android.com/apk/res/android}"
        plays = ElementTree.fromstring(self.run_tool("android", APP_PLAYS_ON="1").stdout)
        service = next(plays.iter("service"))
        self.assertEqual(service.get(space + "foregroundServiceType"), "mediaPlayback")
        self.assertEqual(service.get(space + "exported"), "false")
        self.assertIn("android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK",
                      [p.get(space + "name") for p in plays.iter("uses-permission")])
        quiet = self.run_tool("android").stdout
        self.assertNotIn("FOREGROUND_SERVICE", quiet)
        self.assertNotIn("<service", quiet)

    def test_push_messages_reach_the_app(self):
        space = "{http://schemas.android.com/apk/res/android}"
        root = ElementTree.fromstring(self.run_tool("android", APP_PUSH="1").stdout)
        self.assertEqual([service.get(space + "name") for service in root.iter("service")], ["org.libsdl.app.KestrelPush"])
        self.assertEqual([action.get(space + "name") for action in root.iter("action")], ["com.google.firebase.MESSAGING_EVENT"])
        settings = {data.get(space + "name"): data.get(space + "value") for data in root.iter("meta-data")}
        # Google hears of the device only after the person agreed.
        self.assertEqual(settings["firebase_messaging_auto_init_enabled"], "false")
        self.assertEqual(settings["firebase_messaging_installation_id_enabled"], "true")
        self.assertNotIn("firebase", self.run_tool("android").stdout)

    def test_the_firebase_project_becomes_resources(self):
        def client(bundle, app):
            return {"client_info": {"mobilesdk_app_id": app, "android_client_info": {"package_name": bundle}},
                    "api_key": [{"current_key": f"key & {app}"}]}
        project = self.root / "google-services.json"
        project.write_text(json.dumps({"project_info": {"project_number": "12", "project_id": "news"},
                                       "client": [client("org.example.other", "1:2:a"), client("org.example.news", "1:2:b")]}))
        result = self.run_tool("firebase", project, "org.example.news")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual({value.get("name"): value.text for value in ElementTree.fromstring(result.stdout)},
                         {"google_app_id": "1:2:b", "google_api_key": "key & 1:2:b", "gcm_defaultSenderId": "12", "project_id": "news"})
        result = self.run_tool("firebase", project, "org.example.unknown")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("knows no app org.example.unknown", result.stderr)

    def test_refuses_what_an_app_cannot_own(self):
        for settings in ({"APP_SCHEMES": "https"}, {"APP_SCHEMES": "Counter"}, {"APP_SCHEMES": "a\"b"},
                         {"APP_FILE_TYPES": ".md"}, {"APP_FILE_TYPES": "*"}):
            self.assertNotEqual(self.run_tool("nsis", **settings).returncode, 0, settings)

    def test_app_json_asks_for_one_copy(self):
        path = self.root / "app.json"
        for settings, single in (({}, None), ({"APP_SCHEMES": "counter"}, True), ({"APP_SINGLE_INSTANCE": "1"}, True)):
            self.assertEqual(self.run_tool(path, script="app_info.py", **settings).returncode, 0)
            self.assertEqual(json.loads(path.read_text()).get("single"), single)


if __name__ == "__main__":
    unittest.main()
