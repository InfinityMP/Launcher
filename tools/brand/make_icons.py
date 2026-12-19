"""Makes the programs' icons in data/brand/icons from the Infinity logo. Needs Pillow.

    python tools/brand/make_icons.py <the logo, square, its ring touching no edge>

launcher.ico, updater.ico: the Windows programs' icons, every size Windows asks for.
launcher.png, updater.png: the same at 256, for the windows on Linux and the AppImage.
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parents[2] / "data" / "brand" / "icons"
SIZES = [256, 128, 96, 64, 48, 40, 32, 24, 20, 16]
SMALL = 24  # up to this size only the mark is drawn, larger: the ring and the links would be a blur
BIG = 2048  # what the drawings are made at, then scaled down
DARK = (1, 3, 28)
COLOURS = [(0.0, (0, 244, 255)), (0.3, (40, 160, 255)), (0.52, (130, 80, 255)), (0.75, (215, 25, 245)), (1.0, (255, 0, 215))]


def disc(size, inset=0):
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).ellipse((inset, inset, size - 1 - inset, size - 1 - inset), fill=255)
    return mask


def lit(pixel):
    return max(pixel) > 110


def ring_box(logo):
    """The square the logo's ring fills."""
    w, h = logo.size
    xs = [x for x in range(w) if lit(logo.getpixel((x, h // 2)))]
    ys = [y for y in range(h) if lit(logo.getpixel((w // 2, y)))]
    return xs[0], ys[0], xs[-1] + 1, ys[-1] + 1


def launcher(logo):
    """The logo inside its ring, and for the small sizes its mark alone on the same dark disc."""
    box = ring_box(logo)
    whole = logo.crop(box).resize((BIG, BIG), Image.LANCZOS).convert("RGBA")
    whole.putalpha(disc(BIG, 14))  # the ring is not quite round: its edge a little inside

    # the mark: what is inside the ring, enlarged to the disc's edge
    side = box[2] - box[0]
    ring = round(side * 0.048)
    inner = logo.crop((box[0] + ring, box[1] + ring, box[2] - ring, box[3] - ring))
    mark = inner.resize((BIG, BIG), Image.LANCZOS)
    small = Image.new("RGB", (BIG, BIG), DARK)
    small.paste(mark, (0, 0), disc(BIG, 12))
    small = small.convert("RGBA")
    small.putalpha(disc(BIG, 6))
    return whole, small


def gradient(x0, x1):
    """The logo's colours from x0 to x1."""
    strip = Image.new("RGB", (BIG, 1))
    for x in range(BIG):
        at = min(max((x - x0) / (x1 - x0), 0), 1)
        for (a, ca), (b, cb) in zip(COLOURS, COLOURS[1:]):
            if at <= b:
                t = (at - a) / (b - a)
                strip.putpixel((x, 0), tuple(round(p + (q - p) * t) for p, q in zip(ca, cb)))
                break
    return strip.resize((BIG, BIG))


def updater(thick, radius):
    """Two arrows chasing each other round a circle, in the logo's colours on its dark disc."""
    mask = Image.new("L", (BIG, BIG), 0)
    draw = ImageDraw.Draw(mask)
    c, r, t = BIG / 2, BIG * radius, BIG * thick
    head, gap = t * 1.3, 34  # half the arrow head's width; the degrees between a head's base and the next tail
    point = math.degrees(head * 1.25 / r)

    def at(angle, distance):
        a = math.radians(angle)
        return c + distance * math.cos(a), c + distance * math.sin(a)

    for start in (-160, 20):
        end = start + 180 - gap - point / 2
        draw.arc((c - r - t / 2, c - r - t / 2, c + r + t / 2, c + r + t / 2), start, end + 0.5, fill=255, width=round(t))
        x, y = at(start, r)
        draw.ellipse((x - t / 2, y - t / 2, x + t / 2, y + t / 2), fill=255)
        draw.polygon([at(end, r - head), at(end, r + head), at(end + point, r)], fill=255)
    icon = Image.new("RGB", (BIG, BIG), DARK)
    left, _, right, _ = mask.getbbox()
    icon.paste(gradient(left, right), (0, 0), mask)
    icon = icon.convert("RGBA")
    icon.putalpha(disc(BIG, 6))
    return icon


def save(name, whole, small):
    frames = [(small if s <= SMALL else whole).resize((s, s), Image.LANCZOS) for s in SIZES]
    frames[0].save(OUT / f"{name}.png", optimize=True)
    frames[0].save(OUT / f"{name}.ico", sizes=[(s, s) for s in SIZES], append_images=frames[1:])


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    OUT.mkdir(parents=True, exist_ok=True)
    save("launcher", *launcher(Image.open(sys.argv[1]).convert("RGB")))
    save("updater", updater(0.105, 0.285), updater(0.125, 0.295))


if __name__ == "__main__":
    main()
