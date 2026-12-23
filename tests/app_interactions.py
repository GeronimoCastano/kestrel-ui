"""Headless demo checks. Run after make app.chat app.kmusic."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import unittest
import wave

ROOT = Path(__file__).resolve().parents[1]


def click(key):
    return {"type": "click", "target": key}


def wait(frames):
    return {"type": "wait", "frames": frames}


def elements(node):
    yield node
    for child in node.get("children", []):
        yield from elements(child)


class Apps(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def scene(self, app, events, frames=48, **options):
        script, tree = self.root / "input", self.root / "tree.json"
        script.write_text("".join(json.dumps(event) + "\n" for event in events))
        env = dict(os.environ, KUI_HEADLESS="1", KUI_SCRIPT=str(script), KUI_FRAME_MS="16",
                   KUI_TREE=str(tree), KUI_FRAMES=str(frames), KUI_SYSTEM_THEME="light",
                   CHAT_DB=str(self.root / "account"), CHAT_DEMO_DB=str(self.root / "chat"),
                   KMUSIC_DB=str(self.root / "kmusic"))
        env.update(options)
        subprocess.run([ROOT / "build" / app], cwd=ROOT, env=env, check=True, timeout=30)
        return {node["key"]: node for top in json.loads(tree.read_text())["elements"]
                for node in elements(top) if node.get("key")}

    def appearance(self, app):
        with sqlite3.connect(self.root / app) as db:
            return str(db.execute("SELECT value FROM kv WHERE key='appearance'").fetchone()[0])

    def test_chat(self):
        self.scene("chat", [click("setup-demo")])
        phone = dict(KUI_WINDOW_WIDTH="390", KUI_WINDOW_HEIGHT="844")
        settings = self.scene("chat", [click("settings"), wait(16), click("appearance-2")], **phone)
        self.assertIn("appearance-0", settings)
        self.assertEqual(self.appearance("chat"), "2")
        comma = {"type": "key", "key": 44, "mods": 8 if sys.platform == "darwin" else 2}
        self.assertIn("appearance-0", self.scene("chat", [comma]))
        thread = [click("chat-15550100101@s.whatsapp.net"), wait(25)]
        self.assertTrue(self.scene("chat", thread)["draft-input"]["focused"])
        send = thread + [{"type": "text", "text": "Demo send"}, wait(4), {"type": "key", "key": 13}]
        sent = self.scene("chat", send, 34)
        key = next(k for k in sent if k.startswith("bubble-") and "Demo send" in json.dumps(sent[k]))
        self.assertIn("visualFrame", sent[key])
        self.assertNotIn("visualFrame", self.scene("chat", thread)[key])
        quote = thread + [click("quote-D106")]
        positions = [self.scene("chat", quote, frame, KUI_WINDOW_HEIGHT="620")["bubble-D104"]["frame"][1]
                     for frame in (25, 34, 60)]
        self.assertLess(positions[0], positions[1])
        self.assertLess(positions[1], positions[2])

    def test_chat_records_a_voice_message(self):
        self.scene("chat", [click("setup-demo")])
        record = [click("chat-15550100101@s.whatsapp.net"), wait(25), click("record"), wait(125)]
        self.assertEqual(self.scene("chat", record, 150)["record-time"]["text"], "0:01")
        self.assertFalse("recording" in self.scene("chat", record + [{"type": "key", "key": 27}], 170))
        # Another chat must never get this recording.
        moved = self.scene("chat", record + [click("chat-15550100102@s.whatsapp.net"), wait(4)], 175)
        self.assertFalse("recording" in moved)
        with sqlite3.connect(self.root / "chat") as db:
            voices = "SELECT path FROM messages WHERE kind='voice' AND path!=''"
            self.assertEqual(db.execute(voices).fetchall(), [])
            self.scene("chat", record + [click("record-send")], 170)
            [(path,)] = db.execute(voices).fetchall()
        with wave.open(path) as sound:
            seconds = sound.getnframes() / sound.getframerate()
        os.remove(path)
        self.assertTrue(1.9 < seconds < 2.4, seconds)

    def test_music(self):
        self.scene("kmusic", [click("setup-demo")])
        for mode in (2, 1, 0):
            self.scene("kmusic", [click("profile"), wait(18), click(f"menu-{mode}")])
            self.assertEqual(self.appearance("kmusic"), str(mode))
        panel = [click("panel-close"), wait(20), click("panel-open")]
        self.assertIn("panel-close", self.scene("kmusic", panel))
        # Command-comma opens the settings; elsewhere it is Control-comma.
        comma = [{"type": "key", "key": 44, "mods": 8 if sys.platform == "darwin" else 2}, wait(18)]
        self.assertIn("settings-page", self.scene("kmusic", comma))
        self.assertIn("settings-page", self.scene("kmusic", [click("lyrics-button"), wait(8)] + comma, 60))
        self.scene("kmusic", comma + [click("appearance-2")])
        self.assertEqual(self.appearance("kmusic"), "2")
        self.scene("kmusic", comma + [click("panel-bottom")])
        self.assertIn("panel-open", self.scene("kmusic", []))
        self.scene("kmusic", comma + [click("panel-side")])
        self.assertIn("panel-close", self.scene("kmusic", []))
        phone = self.scene("kmusic", comma, KUI_WINDOW_WIDTH="390", KUI_WINDOW_HEIGHT="844")
        self.assertIn("appearance-0", phone)
        self.assertNotIn("panel-side", phone)
        self.assertIn("setup-start", self.scene("kmusic", comma + [click("settings-log-out")]))
        self.scene("kmusic", [click("setup-demo")])
        lyrics = [click("lyrics-button"), wait(30), click("lyrics-close")]
        self.assertIn("visualFrame", self.scene("kmusic", lyrics, 34)["lyrics-view"])
        self.assertIn("main", self.scene("kmusic", lyrics, 60))
        self.assertIn("main", self.scene("kmusic", lyrics, 34, KUI_REDUCED_MOTION="1"))


if __name__ == "__main__":
    unittest.main()
