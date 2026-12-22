"""Put a folder of preview pictures on one sheet: python pipeline/sheet.py Saved/preview/rooms [columns] [filter]"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

folder, columns = Path(sys.argv[1]), int(sys.argv[2]) if len(sys.argv) > 2 else 4
files = [f for f in sorted(folder.glob("*.png")) if f.stem != "sheet" and (len(sys.argv) < 4 or sys.argv[3] in f.stem)]
wide, high = 640, 360
sheet = Image.new("RGB", (columns * wide, -(-len(files) // columns) * high))
for i, f in enumerate(files):
    picture = Image.open(f).convert("RGB").resize((wide, high))
    ImageDraw.Draw(picture).text((8, 6), f.stem, fill=(255, 255, 0))
    sheet.paste(picture, (i % columns * wide, i // columns * high))
out = folder / "sheet.jpg"
sheet.save(out, quality=88)
print(out, len(files))
