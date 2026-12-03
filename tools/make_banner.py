"""Draws the README banner, docs/images/banner.png (1024x360): the app icon from tools/logo_light.png, the name, and a rounded border.
Run: python tools/make_banner.py
Needs Pillow and the Windows font Arial Rounded MT Bold; change NAME_FONT for other systems."""
import os
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
LOGO = os.path.join(HERE, "logo_light.png")
OUT = os.path.join(HERE, "..", "docs", "images", "banner.png")
NAME_FONT = r"C:\Windows\Fonts\ARLRDBD.TTF"

W, H, S = 1024, 360, 2                   # final size, supersampling factor
BG = (252, 242, 235)                     # the logo's own background, so the icon's corners blend in
ORANGE, INK = (232, 95, 43), (24, 16, 8)
BORDER, RADIUS = 14, 64


def s(v):
    return int(round(v * S))


# icon: the tile from the top of the stacked logo
logo = Image.open(LOGO).convert("RGB")
top = logo.crop((0, 0, logo.width, 190))  # the tile ends at row 182, the wordmark starts at 195
px = top.load()
xs, ys = [], []
for y in range(top.height):
    for x in range(top.width):
        r, g, b = px[x, y]
        if abs(r - BG[0]) + abs(g - BG[1]) + abs(b - BG[2]) > 30:
            xs.append(x)
            ys.append(y)
icon = logo.crop((min(xs) - 2, min(ys) - 2, max(xs) + 3, max(ys) + 3))
ICON = 196
icon = icon.resize((s(ICON), s(ICON)), Image.LANCZOS)

# canvas: transparent corners, filled rounded card, border
img = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle([0, 0, W * S - 1, H * S - 1], radius=s(RADIUS), fill=ORANGE)
d.rounded_rectangle([s(BORDER), s(BORDER), W * S - s(BORDER) - 1, H * S - s(BORDER) - 1], radius=s(RADIUS - BORDER), fill=BG)

# name: "Fan" in ink, "Coils" in orange, "HUB" small and spaced underneath
big = ImageFont.truetype(NAME_FONT, s(118))
small = ImageFont.truetype(NAME_FONT, s(36))
w_fan = d.textlength("Fan", font=big)
w_coils = d.textlength("Coils", font=big)
text_w = w_fan + w_coils
gap = s(40)
total = s(ICON) + gap + text_w
x0 = (W * S - total) / 2
icon_y = (H * S - s(ICON)) / 2
img.paste(icon, (int(x0), int(icon_y)))
tx = x0 + s(ICON) + gap
ty = (H * S) / 2 - s(104)
d.text((tx, ty), "Fan", font=big, fill=INK)
d.text((tx + w_fan, ty), "Coils", font=big, fill=ORANGE)
hx = tx + s(6)
for ch in "HUB":
    d.text((hx, ty + s(142)), ch, font=small, fill=INK)
    hx += d.textlength(ch, font=small) + s(14)

img = img.resize((W, H), Image.LANCZOS)
os.makedirs(os.path.dirname(OUT), exist_ok=True)
img.save(OUT, optimize=True)
print(OUT, img.size, os.path.getsize(OUT), "bytes")
