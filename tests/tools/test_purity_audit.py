"""Framework purity audit: no unsafe, no C, no engine names outside the Kestrel ABI boundary."""
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import purity_audit as audit  # noqa: E402

BOUNDARY = 'boundary\nimport trusted "../engine/include/kui/kui_kestrel.h"\n'
CLEAN = "public function half(x : Int) : Int { return x / 2 }\n"


class PurityAuditTests(unittest.TestCase):
    def tree(self, files):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        base = {"kui/session.kes": BOUNDARY, "kui/ui.kes": CLEAN}
        base.update(files)
        for relative, text in base.items():
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return root

    def test_clean_tree_passes(self):
        report = audit.audit(self.tree({}))
        self.assertTrue(report["pass"])
        self.assertEqual(report["framework_violations"], [])

    def test_std_c_import_in_framework_module_fails(self):
        report = audit.audit(self.tree({"kui/widget.kes": "import std.c.{CInt32}\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["framework_violations"][0]["module"], "kui/widget.kes")
        self.assertEqual(report["framework_violations"][0]["std_c_imports"], ["CInt32"])

    def test_c_import_and_unsafe_in_framework_module_fail(self):
        report = audit.audit(self.tree({"kui/bad.kes": 'import c "x.h"\nunsafe { }\n'}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["framework_violations"][0]["c_imports"], 1)
        self.assertEqual(report["framework_violations"][0]["unsafe_blocks"], 1)

    def test_trusted_import_outside_boundary_fails(self):
        report = audit.audit(self.tree({"kui/other.kes": BOUNDARY}))
        self.assertFalse(report["pass"])
        self.assertIn("kui/other.kes", report["trusted_engine_imports"])

    def test_boundary_may_import_only_the_kestrel_abi_header(self):
        root = self.tree({"kui/session.kes": 'import trusted "../engine/include/kui/kui.h"\n'})
        report = audit.audit(root)
        self.assertFalse(report["pass"])
        self.assertEqual(report["boundary_violations"][0]["module"], "kui/session.kes")

    def test_boundary_std_c_import_fails(self):
        report = audit.audit(self.tree({"kui/session.kes": BOUNDARY + "import std.c.{CInt32}\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["boundary_violations"][0]["std_c_imports"], ["CInt32"])

    def test_boundary_unsafe_fails(self):
        report = audit.audit(self.tree({"kui/session.kes": BOUNDARY + "unsafe { }\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["boundary"][0]["unsafe_blocks"], 1)

    def test_std_cmath_is_not_std_c(self):
        report = audit.audit(self.tree({"kui/math.kes": "import std.cmath.{sin}\n"}))
        self.assertTrue(report["pass"])

    def test_app_std_c_import_fails(self):
        report = audit.audit(self.tree({"apps/demo/main.kes": "import std.c.{CInt32}\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["app_violations"][0]["module"], "apps/demo/main.kes")

    def test_app_trusted_import_fails(self):
        report = audit.audit(self.tree({"apps/demo/main.kes": 'import trusted "x.h"\n'}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["app_violations"][0]["trusted_imports"], 1)

    def test_example_unsafe_fails(self):
        report = audit.audit(self.tree({"examples/demo/app.kes": "unsafe { }\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["example_violations"][0]["module"], "examples/demo/app.kes")

    def test_example_c_import_fails(self):
        report = audit.audit(self.tree({"examples/demo/app.kes": 'import c "x.h"\n'}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["example_violations"][0]["c_imports"], 1)

    def test_comments_and_text_are_not_hazards(self):
        source = '// no unsafe, no C import\nlet label := "unsafe area, CInt32, KuiApp"\n'
        report = audit.audit(self.tree({"examples/demo/app.kes": source}))
        self.assertTrue(report["pass"])
        self.assertEqual(report["example_violations"], [])

    def test_generated_evidence_is_scored(self):
        report = audit.audit(self.tree({"evidence/G18/app.kes": "unsafe { }\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["generated_violations"][0]["module"], "evidence/G18/app.kes")

    def test_boundary_marker_is_required_on_the_engine_boundary(self):
        report = audit.audit(self.tree({"kui/session.kes": 'import trusted "../engine/include/kui/kui_kestrel.h"\n'}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["boundary_violations"][0]["module"], "kui/session.kes")

    def test_boundary_marker_outside_the_boundary_fails(self):
        report = audit.audit(self.tree({"apps/demo/main.kes": "boundary\n"}))
        self.assertFalse(report["pass"])
        self.assertTrue(report["app_violations"][0]["boundary_marked"])

    def test_comments_may_precede_the_boundary_marker(self):
        root = self.tree({"kui/session.kes": "// engine boundary\n" + BOUNDARY})
        self.assertTrue(audit.audit(root)["pass"])

    def test_c_type_in_public_declaration_fails(self):
        report = audit.audit(self.tree({"kui/widget.kes": "public function f(x : CInt32) : void { }\n"}))
        self.assertFalse(report["pass"])
        hit = report["framework_violations"][0]["name_hits"][0]
        self.assertEqual(hit["name"], "CInt32")

    def test_c_type_in_private_declaration_fails(self):
        report = audit.audit(self.tree({"kui/widget.kes": "function g(x : CPointer[Int]) : void { }\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["framework_violations"][0]["name_hits"][0]["name"], "CPointer")

    def test_engine_typedef_in_framework_fails(self):
        source = "public class AppRef {\n    public final handle : KuiApp\n}\n"
        report = audit.audit(self.tree({"kui/widget.kes": source}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["framework_violations"][0]["name_hits"][0]["name"], "KuiApp")

    def test_engine_call_outside_boundary_fails(self):
        report = audit.audit(self.tree({"kui/widget.kes": "function w() : void { kui_app_tick(app, 16) }\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["framework_violations"][0]["name_hits"][0]["name"], "kui_app_tick")

    def test_engine_typedef_in_app_fails(self):
        report = audit.audit(self.tree({"apps/demo/main.kes": "let app : KuiApp := none\n"}))
        self.assertFalse(report["pass"])
        self.assertEqual(report["app_violations"][0]["name_hits"][0]["name"], "KuiApp")

    def test_engine_names_in_strings_and_comments_are_not_hits(self):
        source = '// kui_app_tick and KuiApp are fine here\nlet label := "CInt32 and KuiNode"\n'
        report = audit.audit(self.tree({"kui/widget.kes": source}))
        self.assertTrue(report["pass"])

    def test_repository_has_no_hazards_outside_boundary(self):
        report = audit.audit(ROOT)
        self.assertEqual(report["framework_violations"], [])
        self.assertEqual(report["app_violations"], [])
        self.assertEqual(report["example_violations"], [])
        self.assertEqual(report["boundary_violations"], [])

    def test_repository_passes(self):
        self.assertTrue(audit.audit(ROOT)["pass"])


if __name__ == "__main__":
    unittest.main()
