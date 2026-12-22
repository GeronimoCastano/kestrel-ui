"""Headless checks of hot reload with the real compiler and engine: what a build keeps of the state.

Each variant of one small app is built with `kestrel build --hot` and run headless, from a saved
state file. The checks cover a view change, a field added, a field removed, a field whose type
changed, a field with no JSON form, a broken source, and a SIGTERM stop that still saves the state.

These need a hot-capable compiler in KESTREL_BIN and an engine built by `make engine`. Without them
the tests are skipped, so `make test.tools` runs anywhere. `make test.kui` runs them.
"""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import signal
import stat
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("dev", ROOT / "tools" / "dev.py")
dev = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(dev)


def program(members, caption):
    """A kui app whose state has the given (name, type, initial value) members."""
    declared = "\n".join(f"    public var {name} : {kind}" for name, kind, _ in members)
    initial = "\n".join(f"        this.{name} = {value}" for name, _, value in members)
    return f'''import kui.app.{{run, Ui}}
import kui.ui.{{Node, column, text}}

class Notes {{
{declared}
    new() {{
{initial}
    }}
}}

function view(s : Notes, mut ui : Ui[Notes]) : Node or Error {{
    column(width = ui.safeWidth, height = ui.safeHeight, children = [
        text("{caption}", size = 26.0),
    ])
}}

run("Notes", 320, 180, Notes(), view)?
'''


NAMED_PROGRAM = """import kui.app.{run, Ui}
import kui.ui.{Node, column, text}

class Notes {
    public var count : Int
    public var label : String
    new() { this.count = 0; this.label = "fresh" }
}

function view(s : Notes, mut ui : Ui[Notes]) : Node or Error {
    column(width = ui.safeWidth, height = ui.safeHeight, children = [
        text("Named", size = 26.0),
    ])
}

run(title = "Notes", width = 320, height = 180, state = Notes(), view = view)?
"""

INHERITED_PROGRAM = """import kui.app.{run, Ui}
import kui.ui.{Node, column, text}

class Base {
    public var count : Int
    new() { this.count = 0 }
}

class Derived extends Base {
    public var label : String
    new() {
        super()
        this.label = "fresh"
    }
}

function view(s : Derived, mut ui : Ui[Derived]) : Node or Error {
    column(width = ui.safeWidth, height = ui.safeHeight, children = [
        text("Inherited", size = 26.0),
    ])
}

run("Inherited", 320, 180, Derived(), view)?
"""

ARENA_PROGRAM = """import std.memory
import kui.app.{run, Ui}
import kui.ui.{Node, column, text}

class Vertex {
    public var label : String
    public var next : Option[ArenaRef[Vertex]]
    new() { this.label = "v"; this.next = None }
}

class Graph {
    public var count : Int
    public var nodes : Arena[Vertex]
    public var first : Option[ArenaRef[Vertex]]
    new() {
        let mut arena := Arena()
        let a := arena.insert(Vertex())
        let b := arena.insert(Vertex())
        let mut na := Vertex()
        na.label = "a"
        na.next = Some(b)
        let _ := arena.replace(a, na)
        let mut nb := Vertex()
        nb.label = "b"
        nb.next = Some(a)
        let _ := arena.replace(b, nb)
        this.count = 0
        this.nodes = arena
        this.first = Some(a)
    }
}

function view(s : Graph, mut ui : Ui[Graph]) : Node or Error {
    column(width = ui.safeWidth, height = ui.safeHeight, children = [
        text("Graph", size = 26.0),
    ])
}

run("Graph", 320, 180, Graph(), view)?
"""


RECURSIVE_PROGRAM = """import kui.app.{run, Ui}
import kui.ui.{Node, column, text}

class Child {
    public var name : String
    public var parent : Option[Parent]
    new() { this.name = "child"; this.parent = None }
}

class Parent {
    public var child : Child
    public var title : String
    new() { this.child = Child(); this.title = "parent" }
}

function view(s : Parent, mut ui : Ui[Parent]) : Node or Error {
    column(width = ui.safeWidth, height = ui.safeHeight, children = [
        text("Tree", size = 26.0),
    ])
}

run("Tree", 320, 180, Parent(), view)?
"""


COUNT = ("count", "Int", "0")
LABEL = ("label", "String", '"fresh"')
NOTE = ("note", "String", '"fresh"')
TEXT_COUNT = ("count", "String", '"0"')
STEP = ("step", "(Int) -> Int", "(x : Int) => x + 1")


class HotStateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        compiler = os.environ.get("KESTREL_BIN", "")
        build_dir = ROOT / "build"
        if not compiler or not Path(compiler).is_file():
            raise unittest.SkipTest("set KESTREL_BIN to a hot-capable kestrel (make test.kui does)")
        usage = subprocess.run([compiler, "--help"], capture_output=True, text=True, timeout=60)
        if "--hot" not in usage.stdout + usage.stderr:
            raise unittest.SkipTest("this kestrel has no `build --hot`")
        if not (build_dir / "engine").is_dir():
            raise unittest.SkipTest("the engine is not built (make engine)")
        cls.compiler = compiler
        cls.dir = Path(tempfile.mkdtemp(prefix="hot-state-"))
        cls.env = dict(os.environ, LIBRARY_PATH=dev.library_path(build_dir))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def build(self, name, members, caption="Notes", source=None):
        path = self.dir / f"{name}.kes"
        path.write_text(source if source is not None else program(members, caption),
                        encoding="utf-8")
        output = self.dir / name
        result = subprocess.run(dev.build_command(self.compiler, ROOT, path, output), env=self.env,
                                capture_output=True, text=True, timeout=300)
        return output, result

    def snapshot(self, text):
        state = self.dir / "state.json"
        state.write_text(text, encoding="utf-8")
        os.chmod(state, 0o600)
        return state

    def run_headless(self, binary, state, frames=2, script=None):
        env = dict(self.env, KESTREL_HOT_STATE=str(state), KUI_HEADLESS="1", KUI_FRAME_MS="16",
                   KUI_FRAMES=str(frames))
        if script is not None:
            env["KUI_SCRIPT"] = str(script)
        return subprocess.run([str(binary)], env=env, capture_output=True, text=True, timeout=120)

    def check_run(self, name, members, caption, state, expected):
        binary, built = self.build(name, members, caption)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        result = self.run_headless(binary, state)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")), expected)
        return result.stderr

    def test_view_change_and_added_field_keep_the_saved_fields(self):
        state = self.snapshot('{"count":7,"label":"kept"}')
        base = [COUNT, LABEL]
        self.check_run("base", base, "Notes", state, {"count": 7, "label": "kept"})
        self.assertEqual(stat.S_IMODE(os.stat(state).st_mode), 0o600)
        stderr = self.check_run("view", base, "Items", state, {"count": 7, "label": "kept"})
        self.assertNotIn("not carried over", stderr)
        stderr = self.check_run("added", [COUNT, LABEL, NOTE], "Items", state,
                                {"count": 7, "label": "kept", "note": "fresh"})
        self.assertIn("not carried over: `note` (not in the saved state).", stderr)

    def test_removed_field_is_dropped_and_the_rest_is_kept(self):
        state = self.snapshot('{"count":7,"label":"kept","note":"saved"}')
        stderr = self.check_run("removed", [COUNT, NOTE], "Items", state,
                                {"count": 7, "note": "saved"})
        self.assertNotIn("label", stderr)

    def test_changed_field_type_keeps_the_fresh_value_and_is_named(self):
        state = self.snapshot('{"count":7,"note":"saved"}')
        stderr = self.check_run("retyped", [TEXT_COUNT, NOTE], "Items", state,
                                {"count": "0", "note": "saved"})
        self.assertIn("not carried over: `count` (its saved value does not fit its type).", stderr)

    def test_field_without_a_json_form_keeps_the_fresh_value_and_is_named(self):
        state = self.snapshot('{"count":"4","note":"saved"}')
        stderr = self.check_run("closure", [TEXT_COUNT, NOTE, STEP], "Items", state,
                                {"count": "4", "note": "saved"})
        self.assertIn("not carried over: `step` (its type has no JSON form: ", stderr)

    def test_broken_source_fails_the_build_and_the_fix_builds(self):
        broken = program([COUNT], "Notes").replace("run(\"Notes\"", "run(\"Notes\" BROKEN")
        _, result = self.build("broken", None, source=broken)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("error", result.stdout + result.stderr)
        _, result = self.build("fixed", [COUNT])
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_sigterm_stops_a_running_app_and_saves_its_state(self):
        binary, built = self.build("long", [COUNT, LABEL], "Notes")
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        state = self.snapshot('{"count":5,"label":"stop"}')
        # A headless app also exits when its frames run out. The control gets no signal, so it must
        # still be running when the stopped app has exited. The engine takes KUI_FRAMES below 100000.
        env = dict(self.env, KESTREL_HOT_STATE=str(state), KUI_HEADLESS="1", KUI_FRAME_MS="10",
                   KUI_FRAMES="99999", KESTREL_HOT_WINDOW=str(self.dir / "window.json"))
        spare = self.dir / "control.json"
        spare.write_text("", encoding="utf-8")
        process = subprocess.Popen([str(binary)], env=env, stderr=subprocess.PIPE, text=True)
        control = subprocess.Popen([str(binary)], env=dict(env, KESTREL_HOT_STATE=str(spare)),
                                   stderr=subprocess.DEVNULL)
        try:
            for line in process.stderr:
                if line.strip() == dev.FIRST_FRAME:
                    break
            process.send_signal(signal.SIGTERM)
            err = process.communicate(timeout=30)[1]
            self.assertIsNone(control.poll(), "the control ran out of frames, so this shows nothing")
            self.assertEqual(process.returncode, 0, err)
        finally:
            for app in (process, control):
                if app.poll() is None:
                    app.kill()
                    app.wait()
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")), {"count": 5, "label": "stop"})

    def test_named_state_argument_is_kept(self):
        binary, built = self.build("named", None, source=NAMED_PROGRAM)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        state = self.snapshot('{"count":7,"label":"kept"}')
        result = self.run_headless(binary, state)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")), {"count": 7, "label": "kept"})

    def test_inherited_fields_are_kept(self):
        binary, built = self.build("inherited", None, source=INHERITED_PROGRAM)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        state = self.snapshot('{"count":7,"label":"kept"}')
        result = self.run_headless(binary, state)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("not carried over", result.stderr)
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")), {"count": 7, "label": "kept"})

    def test_recursive_state_types_are_saved_as_trees(self):
        # A child that refers back to its parent type is a type cycle; a value is still a finite tree.
        binary, built = self.build("recursive", None, source=RECURSIVE_PROGRAM)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        tree = {
            "child": {"name": "child", "parent": {"child": {"name": "inner", "parent": None}, "title": "up"}},
            "title": "parent",
        }
        state = self.snapshot(json.dumps(tree))
        result = self.run_headless(binary, state)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("not carried over", result.stderr)
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")), tree)

    def test_a_nested_class_that_lost_a_field_keeps_the_others(self):
        binary, built = self.build("nested", None, source=RECURSIVE_PROGRAM)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        state = self.snapshot('{"child":{"name":"kept","parent":null,"removed":[1,{"x":2}]},"title":"t"}')
        result = self.run_headless(binary, state)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("not carried over", result.stderr)
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")),
                         {"child": {"name": "kept", "parent": None}, "title": "t"})

    def test_arena_graph_cycle_ends_the_save_and_names_the_handles(self):
        # Vertices refer to each other through arena handles: a real cycle. The save must end, keep
        # the plain field, and name the two arena fields as not carried over.
        binary, built = self.build("arena", None, source=ARENA_PROGRAM)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        state = self.snapshot('{"count":7}')
        result = self.run_headless(binary, state)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("not carried over: `nodes`", result.stderr)
        self.assertIn("not carried over: `first`", result.stderr)
        self.assertEqual(json.loads(state.read_text(encoding="utf-8")), {"count": 7})


if __name__ == "__main__":
    unittest.main()
