# SPDX-License-Identifier: GPL-3.0-or-later
"""The Battlefield Vietnam app's icon (BFV port, phase 0): an original drawing, no EA artwork.
A helicopter against a low sun over a jungle treeline. Writes the iPhone/iPad icons and the Vision Pro's
two layers (Back: sky, sun and trees; Front: the helicopter, which floats in front).
Usage: python tools/generate_bfv_icon.py <icons folder> <vision layers folder>   (needs Pillow)"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

S = 4  # drawn at 4x and reduced, for smooth edges
N = 1024 * S


def p(x, y):
    return (x * S, y * S)


def back():
    image = Image.new('RGB', (N, N))
    draw = ImageDraw.Draw(image)
    top, horizon = (22, 48, 44), (214, 120, 46)  # dusk teal-green above, amber at the horizon
    for y in range(N):
        t = min(1, y / (780 * S)) ** 1.6
        draw.line([(0, y), (N, y)], fill=tuple(round(a + (b - a) * t) for a, b in zip(top, horizon)))
    glow = Image.new('L', (N, N), 0)
    ImageDraw.Draw(glow).ellipse([p(512 - 330, 600 - 330), p(512 + 330, 600 + 330)], fill=150)
    image.paste((246, 176, 82), (0, 0), glow.filter(ImageFilter.GaussianBlur(70 * S)))
    draw.ellipse([p(512 - 215, 600 - 215), p(512 + 215, 600 + 215)], fill=(250, 202, 112))
    # The treeline: rounded canopies and palm crowns along the bottom edge.
    tree = (16, 36, 24)
    draw.rectangle([p(0, 850), p(1024, 1024)], fill=tree)
    for x, y, r in [(-20, 820, 90), (90, 790, 80), (190, 815, 70), (300, 780, 95), (420, 820, 75), (520, 800, 85),
                    (630, 825, 70), (740, 785, 95), (860, 815, 80), (970, 795, 90), (1060, 830, 70)]:
        draw.ellipse([p(x - r, y - r * .7), p(x + r, y + r * 1.4)], fill=tree)
    for x, y in [(250, 700), (680, 690), (905, 715)]:
        draw.line([p(x + 14, y + 150), p(x + 4, y + 60), p(x, y)], fill=tree, width=11 * S, joint='curve')
        # Fronds arch out and droop from the crown.
        for angle, length in [(-172, 105), (-145, 95), (-112, 70), (-68, 70), (-35, 95), (-8, 105)]:
            a = math.radians(angle)
            frond = [p(x + length * math.cos(a) * t, y + length * math.sin(a) * t + 75 * t * t)
                     for t in [i / 8 for i in range(9)]]
            draw.line(frond, fill=tree, width=13 * S, joint='curve')
    return image


def front():
    image = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    ink = (14, 22, 16, 255)
    # Fuselage, facing left: a rounded cabin with a sloping nose.
    draw.rounded_rectangle([p(330, 455), p(640, 585)], radius=60 * S, fill=ink)
    draw.polygon([p(345, 470), p(260, 515), p(268, 560), p(360, 585)], fill=ink)
    draw.ellipse([p(250, 492), p(320, 570)], fill=ink)
    # Tail boom, fin and tail rotor.
    draw.polygon([p(620, 478), p(905, 500), p(905, 522), p(620, 560)], fill=ink)
    draw.polygon([p(870, 505), p(905, 420), p(930, 420), p(915, 515)], fill=ink)
    draw.ellipse([p(880, 418), p(960, 498)], outline=ink, width=9 * S)
    # Mast and the main rotor's blur, wide and thin.
    draw.rectangle([p(470, 418), p(492, 460)], fill=ink)
    draw.rounded_rectangle([p(120, 405), p(860, 423)], radius=9 * S, fill=ink)
    # Skids and struts.
    for x in (395, 575):
        draw.line([p(x, 580), p(x - 12, 628)], fill=ink, width=12 * S)
    draw.rounded_rectangle([p(300, 622), p(650, 638)], radius=8 * S, fill=ink)
    draw.line([p(320, 630), p(300, 630), p(276, 604)], fill=ink, width=16 * S, joint='curve')
    return image


def main():
    icons, layers = Path(sys.argv[1]), Path(sys.argv[2])
    icons.mkdir(parents=True, exist_ok=True)
    layers.mkdir(parents=True, exist_ok=True)
    b, f = back(), front()
    b.resize((1024, 1024), Image.LANCZOS).save(layers / 'Back.png')
    f.resize((1024, 1024), Image.LANCZOS).save(layers / 'Front.png')
    flat = b.convert('RGBA')
    flat.alpha_composite(f)
    flat = flat.convert('RGB')
    flat.resize((1024, 1024), Image.LANCZOS).save(icons.parent / 'icon-1024.png')
    for name, size in [('AppIcon60x60@2x.png', 120), ('AppIcon60x60@3x.png', 180),
                       ('AppIcon76x76@2x~ipad.png', 152), ('AppIcon83.5x83.5@2x~ipad.png', 167)]:
        flat.resize((size, size), Image.LANCZOS).save(icons / name)


if __name__ == '__main__':
    main()
