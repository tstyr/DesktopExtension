"""Build the original capsule mark as Windows ICO and MSIX PNGs (Pillow)."""
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "packaging" / "Assets"
ASSETS.mkdir(exist_ok=True)

def mark(size):
    scale = 4
    canvas = Image.new("RGBA", (size * scale, size * scale))
    draw = ImageDraw.Draw(canvas)
    def box(coords):
        return tuple(round(pos * size * scale / 100) for pos in coords)
    def round_rect(coords, radius, fill, outline=None, stroke=1):
        draw.rounded_rectangle(box(coords), round(radius * size * scale / 100),
                               fill=fill, outline=outline, width=max(1, round(stroke * size * scale / 100)))
    round_rect((4, 4, 96, 96), 24, "#202025", "#54525e", 2)
    round_rect((18, 28, 82, 58), 15, "#c7b4ff", "#ede4ff", 2)
    round_rect((22, 31, 78, 52), 11, "#d6c7ff")
    draw.ellipse(box((34, 40, 40, 46)), fill="#3d3058")
    draw.ellipse(box((47, 40, 53, 46)), fill="#3d3058")
    draw.ellipse(box((60, 40, 66, 46)), fill="#3d3058")
    round_rect((27, 70, 73, 76), 3, "#8e80b3")
    return canvas.resize((size, size), Image.Resampling.LANCZOS)

sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
images = [mark(size) for size in sizes]
images[-1].save(ROOT / "src" / "resources" / "DesktopExtension.ico",
                sizes=[(size, size) for size in sizes], append_images=images[:-1])
for name, size in (("StoreLogo", 50), ("Square44", 44), ("Square150", 150)):
    mark(size).save(ASSETS / f"{name}.png")
