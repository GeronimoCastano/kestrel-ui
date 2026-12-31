"""Kestrel ABI generator: exposed shapes, skip reasons, source split and committed freshness."""
import re
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import kestrel_abi as abi  # noqa: E402


def parse(text):
    functions, skipped = {}, {}
    abi.parse_header(text, skipped, functions)
    return functions, skipped


def build_list(path):
    """A CMakeLists.txt with the shared lists of engine/sources.cmake written out."""
    shared = (ROOT / "engine" / "sources.cmake").read_text(encoding="utf-8")
    text = path.read_text(encoding="utf-8")
    for name, body in re.findall(r"set\((\w+)\n(.*?)\n\)", shared, re.S):
        text = text.replace("${" + name + "}", body)
    return text


class KestrelAbiTests(unittest.TestCase):
    def test_every_event_has_a_number_of_its_own(self):
        header = (ROOT / "engine" / "include" / "kui" / "kui.h").read_text(encoding="utf-8")
        kinds = re.findall(r"^#define (KUI_EVENT_\w+) (\d+)$", header, re.M)
        self.assertGreater(len(kinds), 25)
        self.assertEqual(len({number for _, number in kinds}), len(kinds))

    def test_numbers_and_handles_become_doubles(self):
        functions, _ = parse("bool kui_probe(KuiApp app, int count, uint32_t color, double ms, const char *label);")
        header = abi.render_header(list(functions.values()), {})
        self.assertIn("bool kk_probe(double app, double count, double color, double ms, const char *label);", header)

    def test_integer_results_come_back_as_doubles(self):
        functions, _ = parse("int kui_count(KuiApp app);")
        self.assertIn("double kk_count(double app);", abi.render_header(list(functions.values()), {}))

    def test_registry_results_record_their_owner(self):
        functions, _ = parse("KuiJs *kui_js_create(KuiDom *dom);")
        files = {"kui_js_create": "kestrel_abi_js.c"}
        source = abi.render_sources(list(functions.values()), files)["kestrel_abi_js.c"]
        self.assertIn("return kkimpl_register(kui_js_create(c_dom), KKIMPL_JS, dom);", source)

    def test_function_pointer_parameters_are_skipped_with_reason(self):
        functions, skipped = parse("void kui_set_handler(KuiApp app, void (*handler)(int));")
        self.assertNotIn("kui_set_handler", functions)
        self.assertEqual(skipped["kui_set_handler"], "function pointer parameter")

    def test_raw_handle_values_are_not_exposed(self):
        functions, skipped = parse("int64_t kui_node_value(KuiNode node);")
        self.assertNotIn("kui_node_value", functions)
        self.assertEqual(skipped["kui_node_value"], abi.RAW_VALUE)

    def test_only_engine_defined_functions_count_as_definitions(self):
        text = "KuiApp kui_app_create(const char *title) {\n    return 0;\n}\n    return kui_app_create(title);\n"
        self.assertEqual({m.group("name") for m in abi.DEFINITION.finditer(text)}, {"kui_app_create"})

    def test_lifecycle_destroy_releases_registry_slots(self):
        functions, _ = parse("void kui_dom_destroy(KuiDom *dom);")
        files = {"kui_dom_destroy": "kestrel_abi_dom.c"}
        source = abi.render_sources(list(functions.values()), files)["kestrel_abi_dom.c"]
        self.assertIn("kkimpl_release_owned(dom);", source)
        self.assertIn("kkimpl_free(dom);", source)

    def test_each_engine_source_gets_its_own_file(self):
        # A program links the engine objects of the functions it calls. Core and DOM
        # wrappers must not name JS or SQLite functions, or every program would need them.
        functions, _ = parse("void kui_js_destroy(KuiJs *js);\nvoid kui_dom_destroy(KuiDom *dom);\n"
                             "int kui_db_exec(KuiDb db, const char *sql);\n"
                             "void kui_app_tick(KuiApp app, double seconds);")
        files = abi.wrapper_files({"kui_js_destroy": ["js.c"], "kui_dom_destroy": ["dom.c"],
                                   "kui_db_exec": ["db.c"], "kui_app_tick": ["app.c"]})
        sources = abi.render_sources(list(functions.values()), files)
        self.assertIn("kui_js_destroy(", sources["kestrel_abi_js.c"])
        self.assertNotIn("kui_js_", sources["kestrel_abi_dom.c"])
        self.assertNotIn("kui_js_", sources["kestrel_abi_db.c"])
        self.assertNotIn("kui_dom_", sources["kestrel_abi_db.c"])
        for name in ("kui_js_", "kui_db_", "kui_dom_", "kui_app_"):
            self.assertNotIn(name, sources["kestrel_abi.c"])

    def test_platform_variants_get_a_file_of_their_own(self):
        owners = {"kui_platform_apply_chrome": ["platform/chrome_android.c", "platform/chrome_stub.c"],
                  "kui_app_tick": ["app.c"]}
        files = abi.wrapper_files(owners)
        self.assertEqual(files["kui_platform_apply_chrome"], "kestrel_abi_kui_platform_apply_chrome.c")
        self.assertEqual(files["kui_app_tick"], "kestrel_abi_app.c")

    def test_group_file_names_follow_the_engine_source(self):
        self.assertEqual(abi.group_file("js.c"), "kestrel_abi_js.c")
        self.assertEqual(abi.group_file("input/focus.c"), "kestrel_abi_input_focus.c")
        self.assertEqual(abi.group_file("platform/sdl3.c"), "kestrel_abi_platform_sdl3.c")

    def test_text_spans_cross_as_one_double_per_member(self):
        structs = abi.parse_structs((abi.HEADER_DIR / "kui.h").read_text(encoding="utf-8"), {"KuiTextSpan"})
        functions, skipped = {}, {}
        abi.parse_header("void kui_node_text_span(KuiApp app, KuiNode node, const KuiTextSpan *span);",
                         skipped, functions, structs)
        self.assertEqual(skipped, {})
        header = abi.render_header(list(functions.values()), {})
        self.assertIn("void kk_node_text_span(double app, double node, double start, double end, "
                      "double family, double font_size, double color, double background, "
                      "double border_color, double radius, double pad_x, double pad_y, double border, "
                      "double weight, double flags, double shift, double message, "
                      "double hover_color, double active_color, double margin_left, double margin_right);", header)
        source = abi.render_sources(list(functions.values()),
                                    {"kui_node_text_span": "kestrel_abi_app.c"})["kestrel_abi_app.c"]
        self.assertIn("    KuiTextSpan span = {\n        .start = kkimpl_int_in(start),\n", source)
        self.assertIn("        .font_size = font_size,\n        .color = kkimpl_uint32_in(color),\n", source)
        self.assertIn("        .weight = kkimpl_int_in(weight),\n        .flags = kkimpl_uint32_in(flags),\n"
                      "        .shift = shift,\n        .message = kkimpl_int_in(message),\n", source)
        self.assertIn("    kui_node_text_span(c_app, c_node, &span);", source)

    def test_structs_flatten_only_when_listed_and_numeric(self):
        self.assertEqual(abi.parse_structs("typedef struct KuiBox { int x; KuiNode node; } KuiBox;",
                                           {"KuiBox"}), {})
        functions, skipped = {}, {}
        abi.parse_header("void kui_box_set(KuiApp app, const KuiBox *box);", skipped, functions, {})
        self.assertEqual(skipped["kui_box_set"], "unsupported parameter type const KuiBox *")

    def test_struct_pointers_that_are_not_const_stay_unsupported(self):
        structs = abi.parse_structs("typedef struct KuiSpan { int start; } KuiSpan;", {"KuiSpan"})
        functions, skipped = {}, {}
        abi.parse_header("void kui_fill_span(KuiApp app, KuiSpan *span);", skipped, functions, structs)
        self.assertEqual(skipped["kui_fill_span"], "unsupported parameter type KuiSpan *")

    def test_a_listed_struct_that_cannot_flatten_fails_the_generator(self):
        with mock.patch.object(abi, "FLATTENED_STRUCTS", {"KuiNoSuchStruct"}):
            with self.assertRaisesRegex(RuntimeError, "KuiNoSuchStruct"):
                abi.generate()

    def test_committed_files_match_the_headers(self):
        header, sources = abi.generate()
        self.assertEqual(abi.OUT_HEADER.read_text(encoding="utf-8"), header)
        for name, text in sources.items():
            self.assertEqual((abi.SOURCE_DIR / name).read_text(encoding="utf-8"), text, name)

    def test_cmake_lists_every_generated_source(self):
        cmake = build_list(ROOT / "engine" / "CMakeLists.txt")
        _, sources = abi.generate()
        for name in sources:
            if name.endswith(".c"):
                self.assertIn(f"src/{name}", cmake, name)

    def test_platform_lists_wrap_exactly_the_engine_sources_they_build(self):
        # A wrapper is listed on a platform if and only if that platform builds an engine
        # source that defines one of its functions. The shared core has no engine source,
        # and every platform needs it.
        def words(text):
            return {word for line in text.splitlines() for word in line.split("#", 1)[0].split()}

        def lists(listed, source):
            return any(word == f"src/{source}" or word.endswith(f"/src/{source}") for word in listed)

        owners = abi.defined_functions()
        wrapper_owners = {}
        for fn, name in abi.wrapper_files(owners).items():
            wrapper_owners.setdefault(name, set()).update(owners[fn])
        _, sources = abi.generate()
        wrappers = [name for name in sources if name.endswith(".c") and name != abi.OUT_CORE.name]
        platform_lists = {
            "macos": ROOT / "platform" / "macos" / "CMakeLists.txt",
            "ios": ROOT / "platform" / "ios" / "CMakeLists.txt",
            "android": ROOT / "platform" / "android" / "engine" / "CMakeLists.txt",
            "windows": ROOT / "platform" / "windows" / "CMakeLists.txt",
        }
        for platform, path in platform_lists.items():
            built = words(build_list(path))
            self.assertTrue(lists(built, abi.OUT_CORE.name), f"{platform} omits {abi.OUT_CORE.name}")
            for name in wrappers:
                self.assertTrue(wrapper_owners.get(name), f"{name} has no engine source")
                needed = any(lists(built, source) for source in wrapper_owners[name])
                self.assertEqual(lists(built, name), needed, f"{platform}: {name}")

    def test_committed_header_names_no_c_types_or_engine_typedefs(self):
        header = abi.OUT_HEADER.read_text(encoding="utf-8")
        prototypes = [line for line in header.splitlines() if re.match(r"^(double|bool|void) kk_", line)]
        self.assertGreater(len(prototypes), 100)
        for line in prototypes:
            # An Array[double] is a const double pointer and the int count that follows it.
            # Kestrel code passes the array and never names the count.
            shape = re.sub(r"const double \*\w+, int \w+", "const double *values", line)
            self.assertIsNone(re.search(r"\b(int|uint32_t|int64_t|unsigned|size_t|Kui\w*)\b", shape), line)

    def test_keyframes_take_an_array_of_doubles_and_its_count(self):
        header = abi.OUT_HEADER.read_text(encoding="utf-8")
        self.assertIn(
            "void kk_node_keyframes(double app, double node, double prop, const double *values, "
            "int count, double duration_ms, double repeat, double easing);",
            header,
        )


if __name__ == "__main__":
    unittest.main()
