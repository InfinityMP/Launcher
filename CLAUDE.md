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
3. Commit both, push to `main` (no pull request), and wait for CI to pass: it builds and tests each commit once.
4. Tag `v<version>` on that commit and push the tag. CI packs what `main`'s run built, which takes a run that passed, and
   drafts the release, its notes taken from the version's section of `CHANGELOG.md`. Publishing the draft is done by hand.

**A release candidate** (`0.2.0-rc.1`): `INFINITY_CANDIDATE` in `CMakeLists.txt` says `rc.1` ("" in a finished version), the
changelog has a section of that name, and the tag is `v0.2.0-rc.1`, which CI drafts as a pre-release. Leave it marked so: no
finished launcher offers one. A candidate runs beside the finished launcher and shares nothing with it
(`src/core/platform/Candidate.h`), on the network the next version is tried on; it updates to the next one and to the finished
version. `## Unreleased` keeps its lines until the finished version.

The packages carry the programs, `CHANGELOG.md`, `README.md` and `LICENSE`. They never carry `infinity.ini`: the
launcher makes that file beside itself, so copying a new version over an old one keeps the player's.

## Building and testing

- Configure and build with the CMake presets: `cmake --build --preset windows` (llvm-mingw) or `--preset linux`.
- Tests: `build/<preset>/tests/infinity_tests` (doctest). Every change keeps them passing on both systems.

## The games

- No game is built into the launcher. Its games are the apps on Infinity's list, each described whole by the
  `infinity.json` in its release (`docs/infinity-manifest.md`). A new version of a recomp or mod, a new game, its options or
  its texts: a new release of its app, entered on Infinity's site, which approves it by itself for now. No launcher release.
- Approval by hand and its seal are off, not gone: `Seals()` in `src/core/games/ApprovedMods.cpp` switches the seal on again.
- The site and the launcher read `infinity.json` by the same rules. A new rule is a case in `tests/fixtures/manifests.json`
  first, which the site's tests have too, then both programs.
- What an older launcher would misread goes out with `min_launcher` in that app's `infinity.json`.
- The games' submodule `data/games` (InfinityMP/GameLibrary) is for the tests and for `--library <folder>`. The launchers before
  this one take their games from its repository, whose `README.md` says how it is changed and published.

## Texts and languages

- The launcher's words are in `data/i18n/<language>.lang`. Every language has every key of `en.lang`, with its placeholders.
  A game's words come with its app, in the file that `texts` in its `infinity.json` names.
- No language whose script needs a font generated from its texts.

## Code

- C++20. Interfaces where a part has more than one implementation or a test needs a fake; no more than that.
- Game-specific knowledge lives in data (each app's `infinity.json`) and in small, named adapters (`src/core/games/adapters/`).
  Adding a game should not need changes to the shared code.
- Behaviour taken from another project names it in the file's header and in `third_party/README.md`.
