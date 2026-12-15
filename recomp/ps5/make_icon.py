#!/usr/bin/env python3
"""Create a neutral PS5 homebrew icon for SMM2 Recomp."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


OUT = Path(__file__).resolve().parents[1] / "work" / "ps5" / "title" / "icon0.png"
OUT.parent.mkdir(parents=True, exist_ok=True)
image = Image.new("RGB", (512, 512))
pixels = image.load()
for y in range(512):
    for x in range(512):
        t = (x + y) / 1022
        pixels[x, y] = (int(26 + 76 * t), int(38 + 36 * t), int(94 + 82 * t))

draw = ImageDraw.Draw(image)
draw.rounded_rectangle((34, 34, 478, 478), radius=54, outline=(174, 218, 255), width=7)
draw.rounded_rectangle((74, 325, 438, 370), radius=12, fill=(57, 194, 148))
draw.rectangle((74, 367, 438, 390), fill=(35, 119, 99))
for x in (111, 237, 363):
    draw.rounded_rectangle((x, 284, x + 53, 324), radius=9, fill=(251, 212, 118))
    draw.rectangle((x + 8, 293, x + 44, 303), fill=(255, 242, 203))
font_path = next((p for p in (
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    "/usr/share/fonts/truetype/liberation2/LiberationSans-Bold.ttf",
    "/mnt/c/Windows/Fonts/arialbd.ttf",
) if Path(p).is_file()), None)
if font_path is None:
    raise SystemExit("Install a bold TrueType font (DejaVu Sans or Arial) to render the PS5 icon")
font = ImageFont.truetype(font_path, 91)
label = "SMM2"
box = draw.textbbox((0, 0), label, font=font, stroke_width=2)
draw.text(((512 - (box[2] - box[0])) // 2, 117), label, font=font,
          fill=(255, 255, 255), stroke_width=2, stroke_fill=(24, 36, 83))
small = ImageFont.truetype(font_path, 27)
label = "RECOMP"
box = draw.textbbox((0, 0), label, font=small)
draw.text(((512 - (box[2] - box[0])) // 2, 226), label, font=small, fill=(211, 231, 255))
image.save(OUT, optimize=True)
print(OUT)
