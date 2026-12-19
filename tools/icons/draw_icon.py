"""Draws an original 1024 px macOS app icon: a rounded square on Apple's icon grid with a
gradient, a soft shadow and a white glyph. Usage: draw_icon.py chat|music OUT.png"""
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 4096  # drawn at 4x and scaled down, for smooth edges
def scaled(v): return int(v * S / 1024)

def squircle_mask():
    # macOS icon grid: an 824 px body centred in 1024, corner radius about 185 px.
    mask = Image.new('L', (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([scaled(100), scaled(100), scaled(924), scaled(924)], radius=scaled(185), fill=255)
    return mask

def gradient(top, bottom):
    img = Image.new('RGBA', (S, S))
    draw = ImageDraw.Draw(img)
    for y in range(S):
        t = y / (S - 1)
        draw.line([(0, y), (S, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    return img

def chat_glyph(draw):
    # A speech bubble with a tail at the lower left and three dots.
    draw.ellipse([scaled(262), scaled(270), scaled(762), scaled(700)], fill='white')
    draw.polygon([(scaled(318), scaled(600)), (scaled(262), scaled(770)), (scaled(440), scaled(680))], fill='white')
    for x in (402, 512, 622):
        draw.ellipse([scaled(x - 34), scaled(451), scaled(x + 34), scaled(519)], fill=(31, 168, 85, 255))

def music_glyph(draw):
    # Three rising sound arcs, drawn as thick curves.
    for i, (inset, width) in enumerate(((282, 64), (342, 52), (402, 42))):
        box = [scaled(inset - 40), scaled(inset + 30 + i * 18), scaled(1024 - inset + 40), scaled(1024 - inset + 230 + i * 18)]
        draw.arc(box, start=200, end=340, fill='white', width=scaled(width))

def main():
    kind, out = sys.argv[1], sys.argv[2]
    top, bottom, glyph = {'chat': ((62, 214, 120), (21, 160, 80), chat_glyph),
                          'music': ((48, 48, 52), (16, 16, 18), music_glyph)}[kind]
    mask = squircle_mask()
    shadow = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    shadow.putalpha(mask.point(lambda v: int(v * 0.32)))
    shadow = shadow.transform((S, S), Image.AFFINE, (1, 0, 0, 0, 1, -scaled(12))).filter(ImageFilter.GaussianBlur(scaled(14)))
    body = gradient(top, bottom)
    if kind == 'music':
        accent = Image.new('RGBA', (S, S), (0, 0, 0, 0))
        ImageDraw.Draw(accent).ellipse([scaled(190), scaled(190), scaled(834), scaled(834)], fill=(30, 215, 96, 255))
        body.alpha_composite(accent)
    glyph(ImageDraw.Draw(body))
    body.putalpha(mask)
    icon = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    icon.alpha_composite(shadow)
    icon.alpha_composite(body)
    icon.resize((1024, 1024), Image.LANCZOS).save(out)

if __name__ == '__main__':
    main()
