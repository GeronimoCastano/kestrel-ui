"""A whilePressed animation runs while its node is held and is gone once released."""
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
KESTREL = Path(os.environ.get('KESTREL_BIN') or ROOT.parent / 'kestrel' / 'target' / 'release' / 'kestrel')
LINKS = ['kui', 'yogacore', 'c++', 'SDL3', 'freetype', 'harfbuzz', 'unibreak', 'fribidi', 'sqlite3']

APP = '''
import kui.ui.{Node, box, column, row}
import kui.sketch.{sketch, keyframes, Keyframes, LINEAR}
function view(n : Int) : Node =
    column(width = 200.0, height = 200.0, fillColor = 0xFFFFFFFF, align = 2, justify = 2, children = [
        row(key = "held", msg = 1, width = 80.0, height = 80.0, fillColor = 0xFF0000FF,
            align = 2, justify = 2, children = [box(key = "disc", width = 20.0, height = 20.0,
                                                    fillColor = 0x00FF00FF)]),
    ])
const PRESS : List[Keyframes] = [
    keyframes("disc", 75, [0.0, 30.0], 600.0, iterations = 1.0, ease = LINEAR, whenHovered = "held"),
    keyframes("disc", 30, [1.0, 3.0], 600.0, iterations = 1.0, ease = LINEAR,
              whilePressed = true, whenPressed = "held"),
]
match sketch("press", 200, 200, view, state => PRESS) {
    RuntimeError.Io(message) => print(message),
    _ => {},
}
'''

HELD = '{"type": "pointer_move", "x": 100, "y": 100}\n{"type": "pointer_down", "x": 100, "y": 100}\n'
FREE = '{"type": "pointer_move", "x": 100, "y": 100}\n'


class PressAnimation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not KESTREL.exists():
            raise unittest.SkipTest(f'kestrel not built at {KESTREL}')
        cls.directory = tempfile.TemporaryDirectory()
        base = Path(cls.directory.name)
        source = base / 'press.kes'
        source.write_text(APP)
        cls.binary = base / 'press'
        library = ':'.join(['/opt/homebrew/lib', str(ROOT / 'build' / 'engine'),
                            str(ROOT / 'build' / 'yoga'), str(ROOT / 'build' / 'third_party' / 'quickjs')])
        command = [str(KESTREL), 'build']
        for link in LINKS:
            command += ['--link', link]
        command += [str(source), '-o', str(cls.binary)]
        result = subprocess.run(command, cwd=ROOT, env=os.environ | {'LIBRARY_PATH': library},
                                capture_output=True, text=True)
        if result.returncode != 0:
            raise AssertionError(f'build failed\n{result.stdout}{result.stderr}')

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def frame(self, script, frames):
        with tempfile.TemporaryDirectory() as directory:
            script_path = Path(directory) / 'script.jsonl'
            script_path.write_text(script)
            tree = Path(directory) / 'tree.json'
            env = os.environ | {'KUI_HEADLESS': '1', 'KUI_FRAMES': str(frames),
                                'KUI_FRAME_MS': '16.667', 'KUI_SCALE': '1',
                                'KUI_SCRIPT': str(script_path), 'KUI_TREE': str(tree),
                                'KUI_TREE_PRECISE': '1'}
            subprocess.run([str(self.binary)], cwd=ROOT, env=env, check=True, timeout=120,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            data = json.loads(tree.read_text())

            def find(node):
                if isinstance(node, dict):
                    if node.get('key') == 'disc':
                        return node
                    for child in node.get('children') or []:
                        found = find(child)
                        if found:
                            return found
                return None

            for element in data.get('elements') or []:
                found = find(element)
                if found:
                    # The tree only carries visualFrame when it differs from the layout box.
                    found.setdefault('visualFrame', found.get('frame'))
                    return found
            self.fail('node "disc" not found in the tree')

    def test_hover_starts_and_cancels(self):
        inside = self.frame(FREE + '{"type":"wait","frames":60}\n', 20)
        outside = self.frame(FREE + '{"type":"wait","frames":10}\n'
                             '{"type":"pointer_move","x":10,"y":10}\n'
                             '{"type":"wait","frames":60}\n', 20)
        self.assertGreater(inside['visualFrame'][0], outside['visualFrame'][0] + 8.0)
        self.assertAlmostEqual(outside['visualFrame'][0], outside['frame'][0], delta=0.5)

    def test_held_node_grows_and_returns(self):
        # Held: the press animation runs and the box is scaled up part-way through. Released: no
        # animation starts, so the box keeps its laid-out size.
        held = self.frame(HELD + '{"type": "wait", "frames": 60}\n', 20)
        free = self.frame(FREE + '{"type": "wait", "frames": 60}\n', 20)
        self.assertGreater(held['visualFrame'][2], free['visualFrame'][2] + 4.0,
                           f"held {held['visualFrame']} free {free['visualFrame']}")
        # After the press ends the run is cancelled and the box is back at its layout size.
        released = self.frame(HELD + '{"type": "wait", "frames": 5}\n'
                              '{"type": "pointer_up", "x": 100, "y": 100}\n'
                              '{"type": "wait", "frames": 40}\n', 50)
        self.assertAlmostEqual(released['visualFrame'][2], free['visualFrame'][2], delta=0.5)


if __name__ == '__main__':
    unittest.main()
