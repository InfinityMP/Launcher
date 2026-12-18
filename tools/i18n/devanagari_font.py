# /// script
# requires-python = ">=3.12"
# dependencies = ["fonttools>=4.60", "uharfbuzz>=0.50"]
# ///
"""The Hindi syllables as glyphs: data/i18n/hi.syllables.tsv and src/ui/fonts/NotoSansDevanagari-Syllables-Medium.ttf.

Ported from mkw-recomp (tools/i18n/devanagari_font.py), released under MIT by its author.

Why: ImGui shapes no text (src/core/i18n/Scripts.h). So every syllable of the launcher's Hindi texts
(data/i18n/hi.lang, and each game's data/games/<id>/i18n/hi.lang) is shaped here once with HarfBuzz on Noto Sans
Devanagari (SIL OFL 1.1, src/ui/fonts/LICENSE-NotoSansDevanagari.txt; Google Fonts' variable font at a pinned
commit), its glyphs drawn at
their shaped places as one glyph at a private-use code point, and the table written. The launcher cuts each
Devanagari run into the table's syllables, longest first, at load. Rerun after changing a Hindi text: the tests stop
on a syllable the table lacks.

Usage:
  uv run tools/i18n/devanagari_font.py      rewrite the table and the font (downloads the pinned font into build/fonts/)
"""

import hashlib
import io
import sys
import urllib.request
from pathlib import Path

import uharfbuzz as hb
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = Path(__file__).resolve().parents[2]
COMMIT = "2bc5d431b584d89e646214bf6cfa75494e76ceea"  # google/fonts, the last change of ofl/notosansdevanagari (09/09/2026)
URL = f"https://raw.githubusercontent.com/google/fonts/{COMMIT}/ofl/notosansdevanagari/NotoSansDevanagari%5Bwdth,wght%5D.ttf"
SHA256 = "14ec4af41f27482216d1c2229f417ff9b1425e1babb014e57d1d40d03229853e"
WEIGHTS = {"Medium": 500}
TABLE = ROOT / "data" / "i18n" / "hi.syllables.tsv"
FIRST, LAST = 0xF100, 0xF7FF


def is_devanagari(ch: str) -> bool:
    return "\u0900" <= ch <= "\u097f" or "\ua8e0" <= ch <= "\ua8ff"


def runs(text: str) -> list[tuple[bool, str]]:
    """text cut into its Devanagari runs and the rest, in order: (is Devanagari, part)."""
    out: list[tuple[bool, str]] = []
    for ch in text:
        deva = is_devanagari(ch)
        if out and out[-1][0] == deva:
            out[-1] = (deva, out[-1][1] + ch)
        else:
            out.append((deva, ch))
    return out


def cut(run: str, rows: dict[str, int]) -> list[str]:
    """A run cut into the table's syllables, longest first (as src/core/i18n/Scripts.cpp does)."""
    longest = max(map(len, rows))
    out, i = [], 0
    while i < len(run):
        for n in range(min(longest, len(run) - i), 0, -1):
            if run[i : i + n] in rows:
                out.append(run[i : i + n])
                i += n
                break
        else:
            return []
    return out


def source() -> Path:
    path = ROOT / "build" / "fonts" / "NotoSansDevanagari-VF.ttf"
    if not path.is_file():
        path.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(URL, timeout=60) as r:
            path.write_bytes(r.read())
    if hashlib.sha256(path.read_bytes()).hexdigest() != SHA256:
        sys.exit(f"{path}: not the pinned Noto Sans Devanagari (sha256 {SHA256})")
    return path


def texts() -> list[str]:
    out = []
    files = [ROOT / "data/i18n/hi.lang", *sorted(ROOT.glob("data/games/*/i18n/hi.lang"))]  # the games' own texts too
    for file in files:
        for line in file.read_text(encoding="utf-8").splitlines():
            if " = " in line and not line.startswith("#"):
                out.append(line.split(" = ", 1)[1])
    return out


def shape(font: hb.Font, run: str) -> list[tuple[str, list[tuple[int, int, int]], int]]:
    """A Devanagari run as HarfBuzz's clusters: (its text, its glyphs (id, x, y) from its start, its advance)."""
    buf = hb.Buffer()
    buf.add_codepoints([ord(c) for c in run])
    buf.guess_segment_properties()
    hb.shape(font, buf, {})
    starts = sorted({info.cluster for info in buf.glyph_infos}) + [len(run)]
    out = []
    for start, end in zip(starts, starts[1:]):
        glyphs, pen = [], 0
        for info, pos in zip(buf.glyph_infos, buf.glyph_positions):
            if info.cluster == start:
                glyphs.append((info.codepoint, pen + pos.x_offset, pos.y_offset))
                pen += pos.x_advance
        out.append((run[start:end], glyphs, pen))
    return out


def instance(src: Path, weight: int) -> tuple[TTFont, hb.Font]:
    font = instancer.instantiateVariableFont(TTFont(src), {"wght": weight, "wdth": 100})
    buf = io.BytesIO()
    font.save(buf)
    return TTFont(io.BytesIO(buf.getvalue())), hb.Font(hb.Face(buf.getvalue()))


def draw(glyphs, name: str, pen) -> None:
    """A glyph into pen with its components drawn out (the new font has none of the glyphs they name)."""
    rec = DecomposingRecordingPen(glyphs)
    glyphs[name].draw(rec)
    rec.replay(pen)


def write_font(font: TTFont, clusters: dict[str, tuple[list, int]], codes: dict[str, int], out: Path) -> None:
    names = font.getGlyphOrder()
    glyphs = font.getGlyphSet()
    order, outlines, metrics, cmap = [".notdef", "H"], {}, {}, {ord("H"): "H"}
    for name, src in ((".notdef", ".notdef"), ("H", font.getBestCmap()[ord("H")])):
        pen = TTGlyphPen(None)
        draw(glyphs, src, pen)
        outlines[name] = pen.glyph()
        metrics[name] = font["hmtx"][src]
    for syllable, cp in codes.items():
        name = f"uni{cp:04X}"
        parts, advance = clusters[syllable]
        pen = TTGlyphPen(None)
        for gid, x, y in parts:
            draw(glyphs, names[gid], TransformPen(pen, (1, 0, 0, 1, x, y)))
        order.append(name)
        outlines[name] = pen.glyph()
        cmap[cp] = name
        metrics[name] = (advance, 0)
    fb = FontBuilder(font["head"].unitsPerEm, isTTF=True)
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap(cmap)
    fb.setupGlyf(outlines)
    for name, (adv, _) in metrics.items():  # left side bearings from the outlines just built
        metrics[name] = (adv, getattr(outlines[name], "xMin", 0) if outlines[name].numberOfContours else 0)
    fb.setupHorizontalMetrics(metrics)
    fb.setupHorizontalHeader(ascent=font["hhea"].ascent, descent=font["hhea"].descent)
    family = f"Noto Sans Devanagari Syllables {out.stem.rsplit('-', 1)[1]}"
    fb.setupNameTable({"familyName": family, "styleName": "Regular",
                       "copyright": font["name"].getDebugName(0), "licenseDescription": font["name"].getDebugName(13)})  # fmt: skip
    os2 = font["OS/2"]
    fb.setupOS2(sTypoAscender=os2.sTypoAscender, sTypoDescender=os2.sTypoDescender, usWinAscent=os2.usWinAscent,
                usWinDescent=os2.usWinDescent, sCapHeight=os2.sCapHeight, sxHeight=os2.sxHeight, usWeightClass=os2.usWeightClass)  # fmt: skip
    fb.setupPost()
    fb.save(out)
    print(f"{out.relative_to(ROOT)}: {out.stat().st_size} bytes, {len(order)} glyphs")


def main() -> int:
    src = source()
    fonts = {name: instance(src, weight) for name, weight in WEIGHTS.items()}
    cuts: dict[str, list[str]] = {}
    shaped: dict[str, dict[str, tuple[list, int]]] = {name: {} for name in WEIGHTS}
    for text in texts():
        for deva, run in runs(text):
            if not deva or run in cuts:
                continue
            for name, (_, hbfont) in fonts.items():
                clusters = shape(hbfont, run)
                cuts.setdefault(run, [c[0] for c in clusters])
                if [c[0] for c in clusters] != cuts[run]:
                    sys.exit(f"{run!r}: the weights cut it differently")
                for syllable, parts, advance in clusters:
                    shaped[name].setdefault(syllable, (parts, advance))
    syllables = sorted({s for c in cuts.values() for s in c})
    if len(syllables) > LAST - FIRST + 1:
        sys.exit(f"{len(syllables)} syllables: more than U+{FIRST:04X}-{LAST:04X} holds")
    codes = {s: FIRST + i for i, s in enumerate(syllables)}
    header = "# Each Hindi syllable the launcher's texts use and its private-use code point (tools/i18n/devanagari_font.py)"
    with TABLE.open("w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join([header] + [f"{s}\t{cp:04X}" for s, cp in codes.items()]) + "\n")
    wrong = [run for run, c in cuts.items() if cut(run, codes) != c]
    if wrong:
        sys.exit(f"{len(wrong)} runs cut otherwise by the longest-first table, e.g. {wrong[:3]}")
    print(f"{TABLE.relative_to(ROOT)}: {len(syllables)} syllables from {len(cuts)} words")
    for name, (font, _) in fonts.items():
        write_font(font, shaped[name], codes, ROOT / "src/ui/fonts" / f"NotoSansDevanagari-Syllables-{name}.ttf")
    return 0


if __name__ == "__main__":
    sys.exit(main())
