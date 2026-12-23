"""The Android template asks for the network and keeps plain connections on the device."""
import unittest
import xml.etree.ElementTree as xml
from pathlib import Path

MAIN = Path(__file__).resolve().parents[2] / "platform/android/app/src/main"
NAME = "{http://schemas.android.com/apk/res/android}"


class AndroidNetwork(unittest.TestCase):
    def test_the_app_may_use_the_network(self):
        manifest = xml.parse(MAIN / "AndroidManifest.xml").getroot()
        asked = [each.get(f"{NAME}name") for each in manifest.iter("uses-permission")]
        # Without it every request ends with status 0 and no other sign.
        self.assertIn("android.permission.INTERNET", asked)
        self.assertEqual(manifest.find("application").get(f"{NAME}networkSecurityConfig"), "@xml/kestrel_network")

    def test_plain_http_stays_on_the_device(self):
        rules = xml.parse(MAIN / "res/xml/kestrel_network.xml").getroot()
        self.assertEqual(rules.find("base-config").get("cleartextTrafficPermitted"), "false")
        self.assertEqual({each.text for each in rules.iter("domain")}, {"localhost", "127.0.0.1"})


if __name__ == "__main__":
    unittest.main()
