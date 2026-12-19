"""CSS animation timing: several animations, delay, iteration count, direction, fill, play state, the
timing functions per keyframe segment, uneven offsets and implied edge keyframes."""

import importlib.util
import re
import sys
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "web2kui_animation_timing_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

PNG_1X1 = bytes.fromhex(
    "89504e470d0a1a0a0000000d49484452000000010000000108060000001f15c4"
    "890000000d49444154789c6360f8ffff3f0005fe02fea7d9b6150000000049454e44ae426082")


class AnimationTiming(unittest.TestCase):
    def convert(self, html: str, css: str):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / "source"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(html, encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(source, out, 300, 300).convert()
        return (out / "app.kes").read_text(), (out / "REPORT.md").read_text()

    def timing_of(self, code: str, prop: int, key: str = "div-2") -> list[float]:
        """The timing array of the one keyframe call that drives `prop` on `key`."""
        call = re.search(
            rf'nodeKeyframes(?:Color)?Timed\(app, nodeFind\(app, "{re.escape(key)}"\), {prop}, '
            rf"kfStops\d+, [^,]+, kfTiming(\d+)\)", code)
        self.assertIsNotNone(call, code)
        body = re.search(rf"let kfTiming{call.group(1)} : Array\[double\] = \[([^\]]*)\]", code)
        self.assertIsNotNone(body, code)
        return [float(value) for value in body.group(1).split(",")]

    def stops_of(self, code: str, prop: int, key: str = "div-2") -> list[float]:
        call = re.search(
            rf'nodeKeyframes(?:Color)?Timed\(app, nodeFind\(app, "{re.escape(key)}"\), {prop}, '
            rf"kfStops(\d+), ", code)
        self.assertIsNotNone(call, code)
        body = re.search(rf"let kfStops{call.group(1)} : Array\[double\] = \[([^\]]*)\]", code)
        return [float(value) for value in body.group(1).split(",")]

    def test_two_animations_each_drive_their_own_property(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;"
            "animation: fade 300ms ease-out, slide 500ms linear 100ms}"
            "@keyframes fade{from{opacity:0}to{opacity:1}}"
            "@keyframes slide{from{transform:translateX(0px)}to{transform:translateX(40px)}}")
        self.assertEqual(self.timing_of(code, 29)[0], 0.0)
        self.assertEqual(self.timing_of(code, 75)[0], 100.0)
        self.assertIn("500.0, kfTiming", code)
        self.assertNotIn("multiple animations are not supported", report)

    def test_a_later_animation_replaces_an_earlier_one_on_the_same_property(self):
        code, _ = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: first 100ms linear, second 200ms linear}"
            "@keyframes first{from{opacity:0}to{opacity:0.5}}"
            "@keyframes second{from{opacity:1}to{opacity:0.25}}")
        calls = re.findall(r"nodeKeyframesTimed\(app, [^\n]*, 29, kfStops\d+, ([0-9.]+), ", code)
        self.assertEqual(calls, ["200.0"])
        self.assertEqual(self.stops_of(code, 29), [1.0, 0.25])

    def test_delay_fill_iterations_direction_and_play_state_fill_the_timing_array(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;"
            "animation: pulse 400ms ease 50ms 2 alternate both paused}"
            "@keyframes pulse{from{opacity:0}to{opacity:1}}")
        timing = self.timing_of(code, 29)
        self.assertEqual(timing[:5], [50.0, 2.0, 2.0, 3.0, 1.0])
        self.assertEqual(timing[5:7], [0.0, 1.0])
        self.assertEqual(timing[13:20], [4.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0])
        for gap in ("animation delays are not supported", "animation direction is not supported",
                    "animation fill mode is ignored", "animation play state is ignored",
                    "finite iteration counts above one run once"):
            self.assertNotIn(gap, report)

    def test_infinite_iterations_are_negative_one(self):
        code, _ = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: spin 1s linear infinite}"
            "@keyframes spin{from{opacity:0}to{opacity:1}}")
        self.assertEqual(self.timing_of(code, 29)[1], -1.0)

    def test_fractional_iteration_count_is_kept(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: spin 1s linear 1.5}"
            "@keyframes spin{from{opacity:0}to{opacity:1}}")
        self.assertEqual(self.timing_of(code, 29)[1], 1.5)
        self.assertNotIn("fractional or zero iteration counts", report)

    def test_negative_delay_is_kept(self):
        code, _ = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: spin 1s linear -200ms}"
            "@keyframes spin{from{opacity:0}to{opacity:1}}")
        self.assertEqual(self.timing_of(code, 29)[0], -200.0)

    def test_cubic_bezier_and_steps_map_to_engine_easings(self):
        code, report = self.convert(
            '<body><div class="box"></div><div class="step"></div></body>',
            ".box{width:40px;height:20px;animation: a 1s cubic-bezier(0.1, 0.2, 0.3, 0.4)}"
            ".step{width:40px;height:20px;animation: b 1s steps(4, jump-start)}"
            "@keyframes a{from{opacity:0}to{opacity:1}}"
            "@keyframes b{from{opacity:0}to{opacity:1}}")
        box = self.timing_of(code, 29, key="div-2")
        self.assertEqual(box[13:20], [8.0, 1.0, 0.0, 0.1, 0.2, 0.3, 0.4])
        step = self.timing_of(code, 29, key="div-3")
        self.assertEqual(step[13:20], [9.0, 4.0, 1.0, 0.0, 0.0, 0.0, 0.0])
        self.assertNotIn("unsupported timing function", report)

    def test_per_keyframe_timing_applies_to_its_own_segment(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: k 1s linear}"
            "@keyframes k{0%{opacity:0;animation-timing-function:ease-in}"
            "50%{opacity:1}100%{opacity:0.5}}")
        timing = self.timing_of(code, 29)
        self.assertEqual(timing[13], 5.0)
        self.assertEqual(timing[20], 0.0)
        self.assertNotIn("per-keyframe timing is ignored", report)

    def test_uneven_offsets_become_fractions_of_the_timeline(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: k 1s linear}"
            "@keyframes k{0%{opacity:0}25%{opacity:1}100%{opacity:0.5}}")
        timing = self.timing_of(code, 29)
        self.assertEqual(timing[5:8], [0.0, 0.25, 1.0])
        self.assertNotIn("keyframe offsets must be evenly spaced", report)

    def test_missing_edge_keyframes_take_the_element_value(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;opacity:0.8;animation: k 1s linear}"
            "@keyframes k{50%{opacity:0.5}100%{opacity:0}}")
        self.assertEqual(self.stops_of(code, 29), [0.8, 0.5, 0.0])
        self.assertEqual(self.timing_of(code, 29)[5:8], [0.0, 0.5, 1.0])
        self.assertNotIn("0% stop", report)

    def test_linear_function_is_reported_and_falls_back_to_ease(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: k 1s linear(0, 1)}"
            "@keyframes k{from{opacity:0}to{opacity:1}}")
        self.assertIn("linear() timing is not supported", report)
        self.assertEqual(self.timing_of(code, 29)[13], 4.0)

    def test_negative_iteration_count_is_reported(self):
        code, report = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;animation: k 1s linear -2}"
            "@keyframes k{from{opacity:0}to{opacity:1}}")
        self.assertIn("unsupported iteration count", report)
        self.assertEqual(self.timing_of(code, 29)[1], 1.0)

    def test_longhand_lists_repeat_across_animations(self):
        code, _ = self.convert(
            '<body><div class="box"></div></body>',
            ".box{width:40px;height:20px;"
            "animation-name: fade, slide;animation-duration: 1s;animation-iteration-count: 2, infinite}"
            "@keyframes fade{from{opacity:0}to{opacity:1}}"
            "@keyframes slide{from{transform:translateX(0px)}to{transform:translateX(40px)}}")
        self.assertEqual(self.timing_of(code, 29)[1], 2.0)
        self.assertEqual(self.timing_of(code, 75)[1], -1.0)


if __name__ == "__main__":
    unittest.main()
