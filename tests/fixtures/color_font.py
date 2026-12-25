"""Makes color.ttf, the small colour font of engine/tests/test_text_color.c. Needs fontTools."""
from pathlib import Path

from fontTools.colorLib.builder import buildCOLR, buildCPAL
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib.tables.otTables import CompositeMode, ExtendMode, PaintFormat as P

RED, BLUE, CLEAR, INK = 0, 1, 2, 0xFFFF
FULL, HALF = "square", "half"


def box(left, bottom, right, top):
    pen = TTGlyphPen(None)
    pen.moveTo((left, bottom))
    for point in ((left, top), (right, top), (right, bottom)):
        pen.lineTo(point)
    pen.closePath()
    return pen.glyph()


def solid(index, alpha=1.0):
    return {"Format": P.PaintSolid, "PaletteIndex": index, "Alpha": alpha}


def shape(glyph, paint):
    return {"Format": P.PaintGlyph, "Glyph": glyph, "Paint": paint}


def line(*stops, extend=ExtendMode.PAD):
    return {"Extend": extend, "ColorStop": [{"StopOffset": at, "PaletteIndex": index, "Alpha": 1.0} for at, index in stops]}


letters = {
    "A": shape(FULL, solid(RED)),
    "B": shape(FULL, {"Format": P.PaintLinearGradient, "ColorLine": line((0, RED), (1, BLUE)),
                      "x0": 0, "y0": 0, "x1": 1000, "y1": 0, "x2": 0, "y2": 1000}),
    "C": {"Format": P.PaintComposite, "CompositeMode": CompositeMode.SRC_IN,
          "SourcePaint": shape(FULL, solid(BLUE)), "BackdropPaint": shape(HALF, solid(RED))},
    # The left half, turned by a quarter against the clock, is the lower half.
    "D": {"Format": P.PaintRotateAroundCenter, "angle": 90, "centerX": 500, "centerY": 500, "Paint": shape(HALF, solid(RED))},
    "E": [(FULL, RED), (HALF, BLUE)],
    "F": {"Format": P.PaintColrGlyph, "Glyph": "F"},
    "G": shape(FULL, {"Format": P.PaintRadialGradient, "ColorLine": line((0, RED), (1, BLUE)),
                      "x0": 500, "y0": 500, "r0": 0, "x1": 500, "y1": 500, "r1": 500}),
    "H": shape(FULL, {"Format": P.PaintSweepGradient, "ColorLine": line((0, RED), (0.5, RED), (0.5, BLUE), (1, BLUE)),
                      "centerX": 500, "centerY": 500, "startAngle": 0, "endAngle": 360}),
    "I": shape(FULL, solid(INK, 0.5)),
}
glyphs = {".notdef": box(0, 0, 1, 1), FULL: box(0, 0, 1000, 1000), HALF: box(0, 0, 500, 1000)}
glyphs |= {name: box(0, 0, 1000, 1000) for name in [*letters, "Z"]}
font = FontBuilder(1000, isTTF=True)
font.setupGlyphOrder(list(glyphs))
font.setupCharacterMap({ord(name): name for name in [*letters, "Z"]})
font.setupGlyf(glyphs)
font.setupHorizontalMetrics({name: (1000, 0) for name in glyphs})
font.setupHorizontalHeader(ascent=1000, descent=0)
font.setupNameTable({"familyName": "Kestrel Color Test", "styleName": "Regular"})
font.setupOS2(sTypoAscender=1000, sTypoDescender=0)
font.setupPost()
font.font["COLR"] = buildCOLR(letters, glyphMap={name: i for i, name in enumerate(glyphs)})
font.font["CPAL"] = buildCPAL([[(1, 0, 0, 1), (0, 0, 1, 1), (0, 0, 0, 0)]])
font.font["head"].created = font.font["head"].modified = 0
font.font.recalcTimestamp = False
font.save(Path(__file__).with_name("color.ttf"))
