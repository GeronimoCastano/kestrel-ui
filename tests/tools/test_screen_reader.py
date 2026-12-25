"""A screen reader reads and uses an app on Linux, over the accessibility bus that Orca uses.

The app is tests/kui/readerapp.kes. It needs a display, a session bus, at-spi2-core and gir1.2-atspi-2.0.
"""
import os
import subprocess
import sys
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-reader"

if sys.platform == "linux":
    import gi
    gi.require_version("Atspi", "2.0")
    from gi.repository import Atspi


def words(node):
    return Atspi.Text.get_text(node, 0, Atspi.Text.get_character_count(node))


def until(what, seconds=10):
    """The first true answer of `what`; the app answers a frame or two after it is asked."""
    end = time.time() + seconds
    while True:
        try:
            found = what()
        except Exception:  # A node can go away between two questions about it.
            found = None
        if found or time.time() > end:
            return found
        time.sleep(0.05)


@unittest.skipUnless(sys.platform == "linux", "AT-SPI is Linux's")
class ScreenReader(unittest.TestCase):
    def setUp(self):
        Atspi.init()
        # A reader turns the bus on. Apps send nothing until one does.
        subprocess.run(["busctl", "--user", "set-property", "org.a11y.Bus", "/org/a11y/bus", "org.a11y.Status",
                        "IsEnabled", "b", "true"], check=True)
        self.app = subprocess.Popen([BINARY], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        self.addCleanup(self.stop)
        self.window = until(self.find_window, 20)
        self.assertTrue(self.window, "the app never joined the accessibility bus")

    def stop(self):
        self.app.kill()
        self.app.wait()
        self.app.stdout.close()

    def find_window(self):
        Atspi.get_desktop(0).clear_cache()
        desktop = Atspi.get_desktop(0)
        for i in range(desktop.get_child_count()):
            app = desktop.get_child_at_index(i)
            if app is not None and app.get_process_id() == self.app.pid and app.get_child_count() > 0:
                window = app.get_child_at_index(0)
                if window.get_child_count() > 0:
                    return window
        return None

    def nodes(self, at=None):
        at = at or self.window
        at.clear_cache()
        yield at
        for i in range(at.get_child_count()):
            child = at.get_child_at_index(i)
            if child is not None:
                yield from self.nodes(child)

    def find(self, role, name):
        return until(lambda: next((n for n in self.nodes() if n.get_role_name() == role and n.get_name() == name), None))

    def has(self, node, state):
        node.clear_cache()
        return node.get_state_set().contains(state)

    def press(self, node):
        self.assertTrue(node.get_action_iface().do_action(0))

    def test_reads_every_control(self):
        self.assertEqual(self.window.get_name(), "Reader test")
        self.assertTrue(self.find("heading", "Order"))
        name = self.find("entry", "Name")
        self.assertEqual(words(name), "Ada")
        self.assertTrue(self.has(name, Atspi.StateType.EDITABLE))
        gift = self.find("check box", "Gift wrap")
        self.assertFalse(self.has(gift, Atspi.StateType.CHECKED))
        volume = self.find("slider", "Volume")
        self.assertEqual(volume.get_value_iface().get_current_value(), 40.0)
        self.assertEqual(volume.get_value_iface().get_maximum_value(), 100.0)
        self.assertTrue(self.find("combo box", "Select"))
        off = until(lambda: next(n for n in self.nodes() if n.get_name() == "Unavailable" and "button" in n.get_role_name()))
        self.assertFalse(self.has(off, Atspi.StateType.ENABLED))

    def test_a_password_stays_secret(self):
        self.assertTrue(self.find("password text", "Secure field"))
        for node in self.nodes():
            self.assertNotIn("hunter2", node.get_name() + node.get_description())
            if node.get_text_iface() is not None:
                self.assertNotIn("hunter2", words(node))

    def test_presses_and_focus_reach_the_app(self):
        gift = self.find("check box", "Gift wrap")
        self.press(gift)
        self.assertTrue(until(lambda: self.has(gift, Atspi.StateType.CHECKED)))
        name = self.find("entry", "Name")
        self.assertTrue(name.get_component_iface().grab_focus())
        self.assertTrue(until(lambda: self.has(name, Atspi.StateType.FOCUSED)))
        self.assertIn(Atspi.Text.get_caret_offset(name), range(4))

    def test_a_dialog_hides_what_is_behind_it(self):
        send = until(lambda: next(n for n in self.nodes() if n.get_name() == "Send" and "button" in n.get_role_name()))
        self.press(send)
        yes = until(lambda: next(n for n in self.nodes() if n.get_name() == "Yes" and "button" in n.get_role_name()))
        self.assertTrue(yes)
        self.assertFalse([n for n in self.nodes() if n.get_name() == "Gift wrap"])
        self.press(yes)
        self.assertTrue(until(lambda: next(n for n in self.nodes() if n.get_name() == "Sent 1")))

    def test_the_list_of_a_select_opens(self):
        size = self.find("combo box", "Select")
        self.press(size)
        large = until(lambda: next(n for n in self.nodes() if n.get_name() == "Large"))
        self.press(large)
        self.assertTrue(until(lambda: any("Large" in (n.get_name() or "") for n in self.nodes())
                              and not any(n.get_name() == "Small" for n in self.nodes())))


if __name__ == "__main__":
    unittest.main()
