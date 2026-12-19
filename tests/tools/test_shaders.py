"""Committed Vulkan programs must follow both shared renderer stages."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('kui_shaders', ROOT / 'tools/compile_shaders.py')
shaders = importlib.util.module_from_spec(spec)
spec.loader.exec_module(shaders)


class ShaderArtifacts(unittest.TestCase):
    def test_committed_programs_match_renderer(self):
        self.assertTrue(shaders.check(), 'Run python3 tools/compile_shaders.py')

    def test_either_stage_change_invalidates_programs(self):
        vertex, fragment = shaders.sources()
        for changed in ((vertex + '\n', fragment), (vertex, fragment + '\n')):
            with self.subTest(changed=changed[0] != vertex):
                with patch.object(shaders, 'sources', return_value=changed):
                    self.assertFalse(shaders.check())

    def test_missing_and_corrupt_programs_fail(self):
        with tempfile.TemporaryDirectory() as directory:
            out = Path(directory)
            with patch.object(shaders, 'OUT', out):
                self.assertFalse(shaders.check())
                for name in ('quad.vert', 'quad.frag', 'quad_spirv.h'):
                    (out / name).write_bytes((ROOT / 'engine/src/gpu/shaders' / name).read_bytes())
                self.assertTrue(shaders.check())
                header = out / 'quad_spirv.h'
                header.write_text(header.read_text().replace('0x07230203u', '0x07230202u', 1))
                self.assertFalse(shaders.check())
                header.write_bytes((ROOT / 'engine/src/gpu/shaders/quad_spirv.h').read_bytes())
                (out / 'quad.vert').unlink()
                self.assertFalse(shaders.check())

    def test_vertex_uses_shared_metal_geometry(self):
        original = Path.read_text
        def changed(path, *args, **kwargs):
            value = original(path, *args, **kwargs)
            return value.replace('(pos.x - view.z) / view.x * 2.0', '(pos.x - view.z) / view.x * 1.5')
        before, _ = shaders.sources()
        with patch.object(Path, 'read_text', changed):
            after, _ = shaders.sources()
        self.assertNotEqual(before, after)
        self.assertIn('(pos.x - u.view.z) / u.view.x * 1.5', after)


if __name__ == '__main__':
    unittest.main()
