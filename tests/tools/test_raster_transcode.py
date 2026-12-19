"""Images the engine cannot read as stored: WebP and AVIF, EXIF orientation and embedded color profiles."""
import importlib.util
import struct
import sys
import tempfile
import unittest
import warnings
from pathlib import Path
from unittest.mock import patch

from PIL import Image, ImageCms

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("web2kui_raster_subject", ROOT / "tools/web2kui/web2kui.py")
web = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = web
SPEC.loader.exec_module(web)

DISPLAY_P3 = (ROOT / "tests/fixtures/capture-display-p3.icc").read_bytes()
SRGB = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()


class RasterTranscode(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.source = self.root / "source"
        self.out = self.root / "out"
        self.source.mkdir()

    def save(self, name, image, **options):
        path = self.source / name
        image.save(path, **options)
        return path

    def convert(self, body, css=""):
        html = f"<!doctype html><html><body>{body}</body></html>"
        (self.source / "index.html").write_text(html, encoding="utf-8")
        (self.source / "style.css").write_text(css, encoding="utf-8")
        web.Converter(self.source, self.out, 400, 300).convert()
        return (self.out / "app.kes").read_text(encoding="utf-8"), (self.out / "REPORT.md").read_text(encoding="utf-8")

    def engine_png(self, stem):
        """The PNG the converter wrote for the image `stem`: the file the engine reads."""
        matches = list((self.out / "transcoded").glob(f"{stem}-*.png"))
        self.assertEqual(len(matches), 1, matches)
        with Image.open(matches[0]) as image:
            image.load()
            return image.copy()

    def tilted_jpeg(self, name):
        """A 4x2 JPEG with a red top-left pixel and EXIF orientation 6 (rotate 90 degrees clockwise)."""
        image = Image.new("RGB", (4, 2), (0, 0, 0))
        image.putpixel((0, 0), (255, 0, 0))
        exif = Image.Exif()
        exif[0x0112] = 6
        return self.save(name, image, quality=100, subsampling=0, exif=exif.tobytes())

    def test_lossless_webp_with_alpha_keeps_its_pixels(self):
        pixels = Image.new("RGBA", (4, 3))
        pixels.putdata([((i * 37) % 256, (i * 61) % 256, (i * 89) % 256, 200 + i) for i in range(12)])
        self.save("hero.webp", pixels, lossless=True)
        code, report = self.convert('<img src="hero.webp" width="4" height="3">')
        self.assertIn("hero.png", code)
        self.assertNotIn("could not be decoded", report)
        copy = self.engine_png("hero")
        self.assertEqual(copy.mode, "RGBA")
        self.assertEqual(copy.tobytes(), pixels.tobytes())

    def test_opaque_webp_becomes_an_rgb_png(self):
        self.save("photo.webp", Image.new("RGB", (5, 2), (10, 200, 30)), lossless=True)
        code, _ = self.convert('<img src="photo.webp" width="5" height="2">')
        self.assertIn("photo.png", code)
        self.assertEqual(self.engine_png("photo").mode, "RGB")

    def test_avif_becomes_a_png_of_the_same_size_and_color(self):
        self.save("sky.avif", Image.new("RGB", (16, 16), (40, 120, 220)), quality=100)
        code, report = self.convert('<img src="sky.avif" width="16" height="16">')
        self.assertIn("sky.png", code)
        self.assertNotIn("could not be decoded", report)
        copy = self.engine_png("sky")
        self.assertEqual(copy.size, (16, 16))
        for got, want in zip(copy.convert("RGB").getpixel((8, 8)), (40, 120, 220)):
            self.assertLessEqual(abs(got - want), 8)

    def test_webp_background_is_transcoded_for_the_engine(self):
        self.save("pic.webp", Image.new("RGB", (6, 4), (200, 20, 20)), lossless=True)
        code, report = self.convert('<div class="box">x</div>',
                                    ".box{width:60px;height:40px;background-image:url(pic.webp)}")
        self.assertIn("pic.png", code)
        self.assertNotIn("pic.webp", code)
        self.assertNotIn("could not be decoded", report)
        self.assertEqual(self.engine_png("pic").size, (6, 4))

    def test_exif_rotated_jpeg_is_drawn_upright(self):
        self.tilted_jpeg("tilted.jpg")
        code, _ = self.convert('<img src="tilted.jpg" width="2" height="4">')
        self.assertIn("tilted.png", code)
        copy = self.engine_png("tilted").convert("RGB")
        self.assertEqual(copy.size, (2, 4))
        r, g, b = copy.getpixel((1, 0))
        self.assertTrue(r > 200 and g < 60 and b < 60, (r, g, b))

    def test_srgb_tagged_png_keeps_the_engine_path(self):
        self.save("plain.png", Image.new("RGB", (3, 3), (5, 5, 200)), icc_profile=SRGB)
        code, _ = self.convert('<img src="plain.png" width="3" height="3">')
        self.assertIn("plain.png", code)
        self.assertFalse((self.out / "transcoded").exists())

    def test_display_p3_webp_is_converted_to_srgb(self):
        self.save("wide.webp", Image.new("RGB", (1, 1), (128, 255, 0)), lossless=True, icc_profile=DISPLAY_P3)
        self.convert('<img src="wide.webp" width="1" height="1">')
        r, g, b = self.engine_png("wide").convert("RGB").getpixel((0, 0))
        # Display P3 green-yellow lands at (56, 255, 0) in sRGB; the profile sets the red channel.
        self.assertLessEqual(abs(r - 56), 1)
        self.assertLessEqual(abs(g - 255), 1)
        self.assertLessEqual(abs(b - 0), 1)

    def test_unreadable_profile_is_reported_and_the_stored_values_are_drawn(self):
        self.save("odd.png", Image.new("RGB", (2, 2), (9, 99, 199)), icc_profile=b"not a profile")
        _, report = self.convert('<img src="odd.png" width="2" height="2">')
        self.assertIn("embedded color profile could not be converted", report)
        self.assertEqual(self.engine_png("odd").convert("RGB").getpixel((0, 0)), (9, 99, 199))

    def test_undecodable_webp_is_reported_once(self):
        (self.source / "broken.webp").write_bytes(b"not a webp")
        _, report = self.convert('<img src="broken.webp" width="4" height="4">')
        self.assertEqual(report.count("could not be decoded"), 1, report)

    def test_cicp_box_is_read_from_its_fixed_layout(self):
        box = b"\x00\x00\x00\x13" + b"colr" + b"nclx" + struct.pack(">HHHB", 9, 16, 9, 0x80)
        self.assertEqual(web.avif_color_signals(box), (9, 16))
        self.assertIsNone(web.avif_color_signals(b"no color box"))

    def test_pillow_written_avif_color_is_read_as_srgb(self):
        self.save("plain.avif", Image.new("RGB", (8, 8), (10, 200, 30)), quality=100)
        signals = web.avif_color_signals((self.source / "plain.avif").read_bytes())
        self.assertIn(signals, web.SRGB_CICP, signals)
        _, report = self.convert('<img src="plain.avif" width="8" height="8">')
        self.assertNotIn("CICP", report)

    def test_hdr_avif_color_is_reported_rather_than_drawn_as_srgb(self):
        self.save("plain.avif", Image.new("RGB", (8, 8), (10, 200, 30)), quality=100)
        data = bytearray((self.source / "plain.avif").read_bytes())
        struct.pack_into(">HH", data, data.find(b"colr") + 8, 9, 16)  # BT.2020 primaries, PQ transfer
        (self.source / "hdr.avif").write_bytes(bytes(data))
        _, report = self.convert('<img src="hdr.avif" width="8" height="8">')
        self.assertIn("CICP color primaries 9 and transfer 16 are not converted", report)

    def test_profile_check_separates_srgb_from_a_wide_gamut_profile(self):
        self.assertTrue(web.profile_is_srgb(SRGB))
        self.assertFalse(web.profile_is_srgb(DISPLAY_P3))
        self.assertFalse(web.profile_is_srgb(b"not a profile"))

    def test_filter_path_applies_the_orientation_too(self):
        source = self.tilted_jpeg("tilted.jpg")
        dest = self.root / "filtered.png"
        self.assertIsNone(web.filter_raster_asset(source, dest, []))
        with Image.open(dest) as image:
            self.assertEqual(image.size, (2, 4))

    def test_pure_python_pixel_path_does_not_call_getdata(self):
        image = Image.new("RGBA", (2, 2), (10, 20, 30, 255))
        with patch.dict(sys.modules, {"numpy": None}), warnings.catch_warnings(record=True) as caught:
            warnings.simplefilter("always")
            web.filter_raster_pixels(image, [])
        self.assertFalse([w for w in caught if "getdata" in str(w.message)],
                         [str(w.message) for w in caught])


if __name__ == "__main__":
    unittest.main()
