"""Each game's settings words in English, for translators: data/games/<id>/i18n/en.lang from its recomplauncher.json.

The settings page of a game shows its manifest's words (labels, helps, choices, categories) in the player's language
from data/games/<id>/i18n/<language>.lang (the codes of data/i18n), the manifest's English where a file lacks one. A
word's key is the manifest's id of what it names, never its English, so an English edit leaves every translation found:

  <setting id>                 the setting's label
  <setting id>.help            its help
  <setting id>.choice.<index>  a choice's label (0 the first), when it has words to translate (ChoiceNeedsWords in
                               src/core/games/SettingText.cpp, the same rule as below): not "Off" / "On" (the launcher's
                               own settings.off / settings.on), nor a number, a size, an acronym or a name ("60", "4x",
                               "1080p", "SMAA", "Vulkan", "日本語")
  group.<group id>             a category's name, or the name of a heading of the key bindings

The key bindings (infinity.json's "key_bindings") are a category like the others: an action is a setting.

Run it after a manifest changes (the tests stop on an en.lang that differs from its manifest). It also tells, for every
other language, the keys it lacks and the ones en.lang no longer has. A translation whose English changed keeps its key:
look at the diff of en.lang to see what to translate again.

Usage:
  python tools/i18n/game_texts.py            rewrite every game's en.lang, then report the other languages
  python tools/i18n/game_texts.py --check    write nothing; exit 1 when an en.lang is not what it would write
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GAMES = ROOT / "data" / "games"

# Words a choice keeps in every language (mirrors kKeptWords in src/core/games/SettingText.cpp).
KEPT_WORDS = {"fps", "nits", "Mbps", "Vulkan", "OpenGL", "Direct", "Xbox", "PlayStation", "Nintendo", "Intel", "XInput",
              "Recomp", "VSync", "PsychoV"}
SWITCH_WORDS = {"off", "on"}  # the launcher's settings.off / settings.on


def choice_needs_words(label: str) -> bool:
    """A choice's label has a word to translate: a run of ASCII letters, 2 or more, with a lowercase one, not a kept
    word. A run touching anything not ASCII (an endonym, "日本語", "Español") is kept as it is written."""
    if label.strip().lower() in SWITCH_WORDS:
        return False
    word = ""
    for c in label + " ":
        if c.isalpha() or not c.isascii():
            word += c
            continue
        if len(word) >= 2 and word.isascii() and any(ch.islower() for ch in word) and word not in KEPT_WORDS:
            return True
        word = ""
    return False


def escape(value: str) -> str:
    if value != value.strip():
        raise SystemExit(f"a text starts or ends with a space: {value!r}")
    return value.replace("\\", "\\\\").replace("\n", "\\n")


def entries(manifest: dict) -> list[tuple[str, str]]:
    """(key, English) for every word of the manifest's settings page, in the page's order."""
    out: list[tuple[str, str]] = []
    groups = [g.get("id") or g.get("name", "") for g in manifest.get("groups", [])]
    for s in manifest.get("settings", []):
        if s.get("group") and s["group"] not in groups:
            groups.append(s["group"])
    out += [(f"group.{g}", g) for g in groups if g]
    for s in manifest.get("settings", []):
        sid = s["id"]
        if s.get("label"):
            out.append((sid, s["label"]))
        if s.get("help"):
            out.append((f"{sid}.help", s["help"]))
        for i, c in enumerate(s.get("choices", [])):
            if choice_needs_words(c.get("label", "")):
                out.append((f"{sid}.choice.{i}", c["label"]))
    keys = [k for k, _ in out]
    for k in keys:
        if keys.count(k) > 1 or "=" in k or k != k.strip():
            raise SystemExit(f"{manifest.get('name')}: the key {k!r} is not one of a kind")
    return out


def with_key_bindings(manifest: dict, bindings: dict) -> dict:
    """The manifest with infinity.json's "key_bindings" as the launcher adds them: a category after Controls, with its
    headings (named as categories are) and a setting for each action."""
    if not bindings:
        return manifest
    groups = [g.get("id") or g.get("name", "") for g in manifest.get("groups", [])]
    at = groups.index("Controls") + 1 if "Controls" in groups else len(groups)
    sections = bindings["sections"]
    groups = groups[:at] + [bindings["group"]] + groups[at:] + [s["name"] for s in sections]
    actions = [{"group": bindings["group"], **a} for s in sections for a in s["actions"]]
    return {**manifest, "groups": [{"id": g} for g in groups], "settings": manifest.get("settings", []) + actions}


def render(name: str, items: list[tuple[str, str]]) -> str:
    lines = [f"# {name}: its settings' words in English, the source of every other language of this folder.",
             "# Written by tools/i18n/game_texts.py from ../recomplauncher.json: run it again, never edit this file.",
             "# key = value; \"\\n\" is a line break. Keys: see the script."]
    last = ""
    for key, value in items:
        setting = None if key.startswith("group.") else key.split(".")[0]
        if setting != last:
            lines.append("")
            last = setting
        lines.append(f"{key} = {escape(value)}")
    return "\n".join(lines) + "\n"


def keys_of(path: Path) -> set[str]:
    out = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            out.add(line.split("=", 1)[0].strip())
    return out


def main() -> int:
    check = "--check" in sys.argv[1:]
    stale = 0
    for game in sorted(p for p in GAMES.iterdir() if (p / "recomplauncher.json").is_file()):
        manifest = json.loads((game / "recomplauncher.json").read_text(encoding="utf-8"))
        infinity = json.loads((game / "infinity.json").read_text(encoding="utf-8"))
        name = infinity.get("name", game.name)
        items = entries(with_key_bindings(manifest, infinity.get("key_bindings", {})))
        text = render(name, items)
        target = game / "i18n" / "en.lang"
        if check:
            if not target.is_file() or target.read_bytes().decode("utf-8") != text:
                print(f"{target.relative_to(ROOT)}: not what the manifest says; run tools/i18n/game_texts.py")
                stale += 1
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(text.encode("utf-8"))
        print(f"{game.name}: {len(items)} keys")
        english = {k for k, _ in items}
        for other in sorted(target.parent.glob("*.lang")):
            if other.name == "en.lang":
                continue
            have = keys_of(other)
            lacking, gone = english - have, have - english
            if lacking or gone:
                print(f"  {other.stem}: {len(lacking)} to translate, {len(gone)} no longer in en.lang"
                      + (f" ({', '.join(sorted(gone)[:5])}{'…' if len(gone) > 5 else ''})" if gone else ""))
    return 1 if stale else 0


if __name__ == "__main__":
    sys.exit(main())
