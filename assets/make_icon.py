# Tekent het pictogram van de app en de overlay (256x256 JPEG, zoals het homebrew-menu het wil).
# Gebruik: python3 assets/make_icon.py <absoluut pad>/icon.jpg
import sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter
S = 4; N = 256 * S
def box(*v): return [round(a * S) for a in v]
bg = Image.new("RGB", (N, N))
d = ImageDraw.Draw(bg)
for y in range(N):
    t = y / N
    d.line([(0, y), (N, y)], fill=(round(30 - 14 * t), round(36 - 18 * t), round(66 - 26 * t)))
def joycon(colour, dark, left):
    im = Image.new("RGBA", (N, N)); d = ImageDraw.Draw(im)
    x0, x1 = (38, 102) if left else (154, 218)
    c = (left, not left, not left, left)
    d.rounded_rectangle(box(x0, 62, x1, 214), 32 * S, fill=colour, corners=c)
    rail = (x1 - 5, 72, x1, 204) if left else (x0, 72, x0 + 5, 204)
    d.rectangle(box(*rail), fill=dark)
    cx = (x0 + x1) / 2 + (-2 if left else 2)
    sy, by = (102, 158) if left else (162, 106)
    d.ellipse(box(cx - 17, sy - 17, cx + 17, sy + 17), fill=dark)
    d.ellipse(box(cx - 12, sy - 12, cx + 12, sy + 12), fill=(58, 62, 78))
    for dx, dy in ((0, -14), (0, 14), (-14, 0), (14, 0)):
        d.ellipse(box(cx + dx - 6, by + dy - 6, cx + dx + 6, by + dy + 6), fill=(32, 35, 48))
    return im
def place(im, angle, centre):
    im = im.rotate(angle, Image.BICUBIC, center=(centre[0] * S, centre[1] * S))
    sh = Image.new("RGBA", (N, N), (0, 0, 0, 0)); sh.putalpha(im.getchannel("A").point(lambda a: a * 0.5))
    sh = ImageChops.offset(sh, 0, 5 * S).filter(ImageFilter.GaussianBlur(6 * S))
    bg.paste(sh, (0, 0), sh); bg.paste(im, (0, 0), im)
place(joycon((40, 178, 226), (22, 106, 142), True), 8, (70, 138))
place(joycon((255, 98, 76), (164, 52, 40), False), -8, (186, 138))
# De brug: een boog van de ene naar de andere
d = ImageDraw.Draw(bg)
for r, c in ((66, (255, 255, 255)), (46, (170, 182, 214))):
    d.arc(box(128 - r, 88 - r, 128 + r, 88 + r), 212, 328, fill=c, width=7 * S)
    import math
    for a in (212, 328):
        px, py = 128 + (r - 3.5) * math.cos(math.radians(a)), 88 + (r - 3.5) * math.sin(math.radians(a))
        d.ellipse(box(px - 3.5, py - 3.5, px + 3.5, py + 3.5), fill=c)
bg.resize((256, 256), Image.LANCZOS).save(sys.argv[1], "JPEG", quality=95, subsampling=0, progressive=False)
