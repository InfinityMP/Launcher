# Infinity Launcher

One C++ launcher for every game in the Infinity network, on Windows, Linux and the Steam Deck. `README.md` says what it
does; this file covers how the repository is kept.

## Changelog: every release adds to it

`CHANGELOG.md` is the launcher's history. The launcher shows it under the bell on Home (it is built into the program),
every download carries it, and each GitHub release's notes come from it.

- **Every change a player would notice** adds a line under `## Unreleased` in the same commit. Write it for players:
  what changed for them, not how the code does it.
- **Every release** turns `## Unreleased` into `## <version> (<YYYY-MM-DD>)` and starts a new, empty `## Unreleased`
  above it. A release whose section is missing or empty fails CI.
- Newest first. Never rewrite the section of a version already released.

## Releasing a version

1. Set `VERSION` in `CMakeLists.txt` (the launcher's only version; Settings > About and the update check read it).
2. Move `## Unreleased` into the version's section in `CHANGELOG.md`, as above.
3. Commit both, push, and wait for CI on `main` to pass.
4. Tag `v<version>` and push the tag. CI builds every package and drafts the release, its notes taken from the
   version's section of `CHANGELOG.md`. Publishing the draft is done by hand.

The packages carry the programs, `CHANGELOG.md`, `README.md` and `LICENSE`. They never carry `infinity.ini`: the
launcher makes that file beside itself, so copying a new version over an old one keeps the player's.

## Building and testing

- Configure and build with the CMake presets: `cmake --build --preset windows` (llvm-mingw) or `--preset linux`.
- Tests: `build/<preset>/tests/infinity_tests` (doctest). Every change keeps them passing on both systems.

## The game library

- The games are data, in their own repository, InfinityMP/GameLibrary: the submodule `data/games`, built into the launcher
  and replaced by the published one when that is newer. Its `README.md` says how it is changed and published.
- A new version of a recomp or mod, a new game, its options, art or texts: a commit there that raises `revision` in
  `library.json`. No launcher release. Then move the submodule here to it, so a new install starts from the same games.
- What an older launcher would misread goes out with `min_launcher` in that game's `infinity.json`.

## Texts and languages

- The launcher's words are in `data/i18n/<language>.lang` and each game's in `data/games/<id>/i18n/`. Every language
  has every key of `en.lang`, with its placeholders. `data/games/tools/game_texts.py` rewrites each game's `en.lang` from
  its manifests and reports what is left to translate.
- No language whose script needs a font generated from its texts.

## Code

- C++20. Interfaces where a part has more than one implementation or a test needs a fake; no more than that.
- Game-specific knowledge lives in data (`data/games/<id>/`) and in small, named adapters (`src/core/games/adapters/`).
  Adding a game should not need changes to the shared code.
- Behaviour taken from another project names it in the file's header and in `third_party/README.md`.
