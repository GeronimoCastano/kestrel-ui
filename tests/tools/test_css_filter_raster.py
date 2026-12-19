"""Raster PNG/JPEG assets under CSS filter chains.

`grayscale()`, `brightness()` and `contrast()` are affine transforms of the
sRGB encoded channels.  The converter applies them to raster pixels with
Pillow and emits a filtered PNG copy, keeping dimensions, alpha and the
element box.  These tests pin the per-pixel math against the same
`apply_filter` used for colours and SVG, the ancestor/own filter composition
order, alpha preservation, the no-filter copy path, cache reuse and the
immutable source asset.
"""

import importlib.util
import io
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

from PIL import Image

SPEC = importlib.util.spec_from_file_location(
    "web2kui_css_filter_raster_subject",
    Path(__file__).resolve().parents[2] / "tools/web2kui/web2kui.py",
)
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

# Deliberately varied: opaque, partial alpha and fully transparent, with
# colours whose channel order changes under brightness/contrast.
TEXTURE_PIXELS = [
    (225, 29, 72, 255), (37, 99, 235, 255), (34, 197, 94, 128), (245, 158, 11, 0),
    (255, 255, 255, 255), (0, 0, 0, 255), (128, 128, 128, 64), (10, 20, 30, 200),
]
TEXTURE_SIZE = (4, 2)


def image_bytes(pixels, size=TEXTURE_SIZE, mode="RGBA", fmt="PNG", **save_args) -> bytes:
    image = Image.new(mode, size)
    image.putdata(pixels)
    buffer = io.BytesIO()
    image.save(buffer, format=fmt, **save_args)
    return buffer.getvalue()


def rgba_pixels(path: Path) -> tuple[tuple[int, int, int, int], ...]:
    with Image.open(path) as image:
        raw = image.convert("RGBA").tobytes()
        size = image.size
    pixels = tuple(tuple(raw[index:index + 4]) for index in range(0, len(raw), 4))
    return size, pixels


def expected_pixels(pixels, ops):
    output = []
    for red, green, blue, alpha in pixels:
        color = web.apply_filter((red << 24) | (green << 16) | (blue << 8) | alpha, ops)
        output.append(((color >> 24) & 0xFF, (color >> 16) & 0xFF,
                       (color >> 8) & 0xFF, color & 0xFF))
    return tuple(output)


class CssFilterRasterTests(unittest.TestCase):
    def convert(self, css: str, body: str, assets: dict[str, bytes],
                width: int = 300, height: int = 200):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        source = Path(temp.name) / f"src-{self._testMethodName}"
        out = Path(temp.name) / "out"
        source.mkdir()
        (source / "index.html").write_text(
            f"<!doctype html><html><head><meta charset=\"utf-8\"></head><body>{body}</body></html>",
            encoding="utf-8")
        (source / "style.css").write_text(css, encoding="utf-8")
        for name, content in assets.items():
            (source / name).write_bytes(content)
        generated = web.ROOT / "evidence/S2/generated" / source.name
        self.addCleanup(shutil.rmtree, generated, True)
        converter = web.Converter(source, out, width, height)
        converter.convert()
        return ((out / "app.kes").read_text(), (out / "REPORT.md").read_text(),
                converter.unsupported, source, generated)

    def generated_assets(self, generated: Path) -> list[Path]:
        directory = generated / "assets"
        return sorted(directory.glob("*")) if directory.exists() else []

    # -- per-pixel math ----------------------------------------------------

    def test_filtered_pixels_match_apply_filter_for_every_supported_chain(self):
        source_bytes = image_bytes(TEXTURE_PIXELS)
        source = Path(tempfile.mkdtemp()) / "texture.png"
        self.addCleanup(shutil.rmtree, source.parent, True)
        source.write_bytes(source_bytes)
        original = rgba_pixels(source)
        chains = (
            "grayscale(1)", "grayscale(0.5)", "brightness(0.45)", "brightness(1.5)",
            "contrast(2)", "contrast(0.4)",
            "grayscale(1) brightness(0.45)", "contrast(2) brightness(0.5)",
            "brightness(0.5) contrast(2)", "grayscale(0.25) contrast(1.6) brightness(1.2)",
            "sepia(0.6)", "sepia(1) saturate(0.5)", "saturate(2.5)", "hue-rotate(120deg)",
            "hue-rotate(-30deg) invert(0.1)", "invert(0.4)",
            "sepia(0.5) saturate(1.5) hue-rotate(-30deg) invert(0.1)",
        )
        for chain in chains:
            with self.subTest(chain=chain):
                ops, issue = web.parse_filter_chain(chain)
                self.assertIsNone(issue)
                dest = source.parent / "filtered.png"
                web.filter_raster_asset(source, dest, ops)
                size, filtered = rgba_pixels(dest)
                self.assertEqual(size, original[0])
                self.assertEqual(filtered, expected_pixels(original[1], ops))

    def test_pure_python_pixel_path_matches_the_scalar_math_without_numpy(self):
        import unittest.mock
        ops, _ = web.parse_filter_chain("grayscale(0.5) contrast(1.6)")
        image = Image.new("RGBA", TEXTURE_SIZE)
        image.putdata(TEXTURE_PIXELS)
        with unittest.mock.patch.dict(sys.modules, {"numpy": None}):
            filtered = web.filter_raster_pixels(image, ops)
        raw = filtered.tobytes()
        pixels = tuple(tuple(raw[index:index + 4]) for index in range(0, len(raw), 4))
        self.assertEqual(pixels, expected_pixels(TEXTURE_PIXELS, ops))

    def test_alpha_and_transparent_rgb_sentinel_are_preserved(self):
        ops, _ = web.parse_filter_chain("grayscale(1) brightness(0.5)")
        source = Path(tempfile.mkdtemp()) / "alpha.png"
        self.addCleanup(shutil.rmtree, source.parent, True)
        source.write_bytes(image_bytes(TEXTURE_PIXELS))
        dest = source.parent / "alpha-filtered.png"
        web.filter_raster_asset(source, dest, ops)
        with Image.open(dest) as image:
            self.assertEqual(image.mode, "RGBA")
            self.assertEqual(image.size, TEXTURE_SIZE)
            raw = image.tobytes()
        filtered = [tuple(raw[index:index + 4]) for index in range(0, len(raw), 4)]
        source_alpha = [pixel[3] for pixel in TEXTURE_PIXELS]
        self.assertEqual([pixel[3] for pixel in filtered], source_alpha)
        self.assertEqual(filtered[3], TEXTURE_PIXELS[3])
        self.assertEqual(filtered[6], expected_pixels([TEXTURE_PIXELS[6]], ops)[0])

    # -- emitted assets ----------------------------------------------------

    def test_img_under_filter_emits_filtered_png_and_keeps_its_box(self):
        css = ".shot{display:block;width:48px;height:24px;filter:grayscale(1)}"
        body = '<img id="shot" class="shot" src="texture.png" alt="">'
        original = image_bytes(TEXTURE_PIXELS)
        code, report, unsupported, source, generated = self.convert(
            css, body, {"texture.png": original})
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)
        self.assertIn('image(key = "shot"', code)
        self.assertIn("width = 48.0, height = 24.0", code)
        filtered_assets = [path for path in self.generated_assets(generated)
                           if path.name.startswith("texture-filter-")]
        self.assertEqual(len(filtered_assets), 1)
        self.assertEqual(filtered_assets[0].suffix, ".png")
        ops, _ = web.parse_filter_chain("grayscale(1)")
        self.assertEqual(rgba_pixels(filtered_assets[0]),
                         (TEXTURE_SIZE, expected_pixels(TEXTURE_PIXELS, ops)))
        # The original source asset must never be rewritten.
        self.assertEqual((source / "texture.png").read_bytes(), original)

    def test_background_image_under_filter_emits_filtered_png(self):
        css = (".bg{width:48px;height:24px;filter:brightness(0.45);"
               "background-image:url(texture.png);background-size:cover}")
        body = '<div id="bg" class="bg"></div>'
        original = image_bytes(TEXTURE_PIXELS)
        code, report, unsupported, source, generated = self.convert(
            css, body, {"texture.png": original})
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)
        filtered = [path for path in self.generated_assets(generated)
                    if path.name.startswith("texture-filter-")]
        self.assertEqual(len(filtered), 1)
        self.assertIn(filtered[0].name, code)
        ops, _ = web.parse_filter_chain("brightness(0.45)")
        self.assertEqual(rgba_pixels(filtered[0]),
                         (TEXTURE_SIZE, expected_pixels(TEXTURE_PIXELS, ops)))
        self.assertEqual((source / "texture.png").read_bytes(), original)

    def test_nested_ancestor_filters_compose_before_the_own_filter(self):
        css = (".outer{width:60px;height:60px;filter:contrast(2)}"
               ".inner{display:block;width:40px;height:40px;filter:brightness(0.5)}")
        body = '<div class="outer"><img id="inner" class="inner" src="texture.png" alt=""></div>'
        _code, _report, unsupported, _source, generated = self.convert(
            css, body, {"texture.png": image_bytes(TEXTURE_PIXELS)})
        self.assertEqual(unsupported, [])
        filtered = [path for path in self.generated_assets(generated)
                    if path.name.startswith("texture-filter-")]
        self.assertEqual(len(filtered), 1)
        own_then_ancestor, _ = web.parse_filter_chain("brightness(0.5) contrast(2)")
        ancestor_then_own, _ = web.parse_filter_chain("contrast(2) brightness(0.5)")
        expected = expected_pixels(TEXTURE_PIXELS, own_then_ancestor)
        self.assertEqual(rgba_pixels(filtered[0]), (TEXTURE_SIZE, expected))
        self.assertNotEqual(expected, expected_pixels(TEXTURE_PIXELS, ancestor_then_own))

    def test_nested_ancestor_filter_composes_on_a_background_image(self):
        css = (".outer{width:60px;height:60px;filter:grayscale(1)}"
               ".inner{width:40px;height:40px;filter:brightness(0.5);"
               "background-image:url(texture.png);background-size:cover}")
        body = '<div class="outer"><div id="inner" class="inner"></div></div>'
        _code, _report, unsupported, _source, generated = self.convert(
            css, body, {"texture.png": image_bytes(TEXTURE_PIXELS)})
        self.assertEqual(unsupported, [])
        filtered = [path for path in self.generated_assets(generated)
                    if path.name.startswith("texture-filter-")]
        self.assertEqual(len(filtered), 1)
        ops, _ = web.parse_filter_chain("brightness(0.5) grayscale(1)")
        self.assertEqual(rgba_pixels(filtered[0]),
                         (TEXTURE_SIZE, expected_pixels(TEXTURE_PIXELS, ops)))

    def test_composed_chain_on_a_raster_matches_the_colour_path(self):
        # The same chain applied to a solid fill and to a 1x1 pixel must agree.
        ops, _ = web.parse_filter_chain("grayscale(0.5) contrast(1.6) brightness(1.2)")
        color = 0xE11D48FF
        expected = web.apply_filter(color, ops)
        source_pixels = [((color >> 24) & 0xFF, (color >> 16) & 0xFF,
                          (color >> 8) & 0xFF, color & 0xFF)]
        source = Path(tempfile.mkdtemp()) / "solid.png"
        self.addCleanup(shutil.rmtree, source.parent, True)
        source.write_bytes(image_bytes(source_pixels, size=(1, 1)))
        dest = source.parent / "solid-filtered.png"
        web.filter_raster_asset(source, dest, ops)
        _size, filtered = rgba_pixels(dest)
        self.assertEqual(filtered, ((
            (expected >> 24) & 0xFF, (expected >> 16) & 0xFF,
            (expected >> 8) & 0xFF, expected & 0xFF),))

    def test_same_source_and_filter_is_written_once(self):
        css = (".shot{display:block;width:32px;height:16px}"
               ".gray{filter:grayscale(1)}"
               ".dark{filter:brightness(0.5)}")
        body = ('<img id="one" class="shot gray" src="texture.png" alt="">'
                '<img id="two" class="shot gray" src="texture.png" alt="">'
                '<img id="three" class="shot dark" src="texture.png" alt="">')
        code, _report, unsupported, _source, generated = self.convert(
            css, body, {"texture.png": image_bytes(TEXTURE_PIXELS)})
        self.assertEqual(unsupported, [])
        filtered = [path for path in self.generated_assets(generated)
                    if path.name.startswith("texture-filter-")]
        self.assertEqual(len(filtered), 2)
        gray_path = next(path for path in filtered
                         if rgba_pixels(path)[1] == expected_pixels(
                             TEXTURE_PIXELS, web.parse_filter_chain("grayscale(1)")[0]))
        relative = f'path = "evidence/S2/generated/{generated.name}/assets/{gray_path.name}"'
        self.assertEqual(code.count(relative), 2)

    def test_raster_without_a_filter_is_copied_unchanged(self):
        css = (".shot{display:block;width:32px;height:16px}"
               ".bg{width:32px;height:16px;background-image:url(texture.png)}")
        body = ('<img id="shot" class="shot" src="texture.png" alt="">'
                '<div id="bg" class="bg"></div>')
        original = image_bytes(TEXTURE_PIXELS)
        code, report, unsupported, source, generated = self.convert(
            css, body, {"texture.png": original})
        self.assertEqual(unsupported, [])
        self.assertIn("Unsupported: 0", report)
        self.assertEqual([path.name for path in self.generated_assets(generated)],
                         ["texture.png"])
        self.assertEqual((generated / "assets" / "texture.png").read_bytes(), original)
        self.assertIn("assets/texture.png", code)
        self.assertNotIn("texture-filter-", code)
        self.assertEqual((source / "texture.png").read_bytes(), original)

    def test_jpeg_input_emits_a_png_with_the_same_dimensions(self):
        source_bytes = image_bytes([(225, 29, 72)] * 12, size=(4, 3), mode="RGB",
                                   fmt="JPEG", quality=100, subsampling=0)
        probe = Path(tempfile.mkdtemp()) / "probe.jpg"
        self.addCleanup(shutil.rmtree, probe.parent, True)
        probe.write_bytes(source_bytes)
        with Image.open(probe) as image:
            decoded = image.convert("RGB").tobytes()
        source_pixels = [(decoded[index], decoded[index + 1], decoded[index + 2], 255)
                         for index in range(0, len(decoded), 3)]
        css = ".shot{display:block;width:40px;height:30px;filter:contrast(1.5)}"
        body = '<img id="shot" class="shot" src="photo.jpg" alt="">'
        code, _report, unsupported, source, generated = self.convert(
            css, body, {"photo.jpg": source_bytes})
        self.assertEqual(unsupported, [])
        filtered = [path for path in self.generated_assets(generated)
                    if path.name.startswith("photo-filter-")]
        self.assertEqual(len(filtered), 1)
        self.assertEqual(filtered[0].suffix, ".png")
        ops, _ = web.parse_filter_chain("contrast(1.5)")
        self.assertEqual(rgba_pixels(filtered[0]),
                         ((4, 3), expected_pixels(source_pixels, ops)))
        self.assertEqual((source / "photo.jpg").read_bytes(), source_bytes)

    def test_undecodable_raster_keeps_the_box_with_a_transparent_placeholder(self):
        css = ".shot{display:block;width:40px;height:20px;filter:grayscale(1)}"
        body = '<img id="shot" class="shot" src="broken.png" alt="">'
        code, report, unsupported, _source, generated = self.convert(
            css, body, {"broken.png": b"not an image"})
        self.assertEqual(len(unsupported), 1)
        self.assertIn("could not be filtered", unsupported[0][3])
        self.assertIn("Unsupported: 1", report)
        self.assertIn('image(key = "shot"', code)
        filtered = [path for path in self.generated_assets(generated)
                    if path.name.startswith("broken-filter-")]
        self.assertEqual(len(filtered), 1)
        self.assertEqual(rgba_pixels(filtered[0]), ((1, 1), ((0, 0, 0, 0),)))


if __name__ == "__main__":
    unittest.main()
