"""Draws the fairground banner at the top of the README: docs/images/banner.png (1600x440).
Run: python tools/make_banner.py
Needs Pillow and two Windows fonts (Rockwell Extra Bold, Segoe UI Bold); change TITLE_FONT / TEXT_FONT for other systems."""
import math
import os
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "docs", "images", "banner.png")
TITLE_FONT = r"C:\Windows\Fonts\ROCKB.TTF"
TEXT_FONT = r"C:\Windows\Fonts\segoeuib.ttf"

W, H, S = 1600, 440, 2           # final size, supersampling factor (drawn big, scaled down for smooth edges)
ORANGE, CREAM, YELLOW = (232, 95, 43), (255, 248, 243), (255, 204, 69)
DEEP, NIGHT, SHADE = (204, 63, 5), (10, 8, 6), (30, 22, 16)


def s(v):
    return int(round(v * S))


img = Image.new("RGB", (W * S, H * S), NIGHT)
d = ImageDraw.Draw(img)

# awning: alternating stripes with a scalloped edge
n, sw, bar = 16, W // 16, 110
for i in range(n):
    x0, x1 = i * sw, (i + 1) * sw
    col = ORANGE if i % 2 == 0 else CREAM
    d.ellipse([s(x0), s(bar - 50 + 7), s(x1), s(bar + 50 + 7)], fill=SHADE)  # shadow under the scallop
    d.rectangle([s(x0), 0, s(x1), s(bar)], fill=col)
    d.ellipse([s(x0), s(bar - 50), s(x1), s(bar + 50)], fill=col)

# marquee frame with light bulbs
fx0, fy0, fx1, fy1 = 60, 190, 1540, 410
d.rounded_rectangle([s(fx0), s(fy0), s(fx1), s(fy1)], radius=s(34), outline=DEEP, width=s(5))
bulbs = []
step = 38
for x in range(fx0 + 30, fx1 - 20, step):
    bulbs += [(x, fy0), (x, fy1)]
for y in range(fy0 + step, fy1 - 10, step):
    bulbs += [(fx0, y), (fx1, y)]
glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
gd = ImageDraw.Draw(glow)
for (x, y) in bulbs:
    gd.ellipse([s(x - 15), s(y - 15), s(x + 15), s(y + 15)], fill=YELLOW + (110,))
glow = glow.filter(ImageFilter.GaussianBlur(s(7)))
img.paste(glow, (0, 0), glow)
d = ImageDraw.Draw(img)
for (x, y) in bulbs:
    d.ellipse([s(x - 8), s(y - 8), s(x + 8), s(y + 8)], fill=YELLOW)
    d.ellipse([s(x - 4), s(y - 5), s(x + 1), s(y)], fill=CREAM)  # highlight

# title and tagline
title = ImageFont.truetype(TITLE_FONT, s(128))
tag = ImageFont.truetype(TEXT_FONT, s(34))
tx, ty = 110, 222
d.text((s(tx + 7), s(ty + 7)), "FanCoils Hub", font=title, fill=DEEP)
d.text((s(tx), s(ty)), "FanCoils Hub", font=title, fill=CREAM)
d.text((s(tx + 6), s(358)), "Smart fan coils without needing a smart home", font=tag, fill=YELLOW)

# admission ticket, tilted
tw, th = 290, 130
tk = Image.new("RGBA", (s(tw), s(th)), (0, 0, 0, 0))
td = ImageDraw.Draw(tk)
td.rounded_rectangle([0, 0, s(tw) - 1, s(th) - 1], radius=s(14), fill=YELLOW)
td.rounded_rectangle([s(8), s(8), s(tw) - s(9), s(th) - s(9)], radius=s(9), outline=DEEP, width=s(3))
for y in range(16, th - 12, 14):  # perforation
    td.ellipse([s(tw - 58 - 3), s(y), s(tw - 58 + 3), s(y + 6)], fill=NIGHT)
line1 = ImageFont.truetype(TITLE_FONT, s(29))
line2 = ImageFont.truetype(TITLE_FONT, s(56))
td.text((s(24), s(20)), "ADMIT ONE", font=line1, fill=DEEP)
td.text((s(24), s(56)), "FREE", font=line2, fill=DEEP)
cx, cy, ro, ri = tw - 29, th / 2, 15, 6.5  # five-point star on the stub
pts = []
for k in range(10):
    a = -math.pi / 2 + k * math.pi / 5
    r = ro if k % 2 == 0 else ri
    pts.append((s(cx + r * math.cos(a)), s(cy + r * math.sin(a))))
td.polygon(pts, fill=DEEP)
tk = tk.rotate(-8, resample=Image.BICUBIC, expand=True)
img.paste(tk, (s(1228), s(205)), tk)

img = img.resize((W, H), Image.LANCZOS)
os.makedirs(os.path.dirname(OUT), exist_ok=True)
img.save(OUT, optimize=True)
print(OUT, img.size, os.path.getsize(OUT), "bytes")
