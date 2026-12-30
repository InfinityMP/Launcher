# Infinity Launcher

One launcher for every game in the Infinity network.

Open it, sign in with Discord, pick a game. The launcher handles the rest: it downloads the recomp, builds it from your
own copy of the game, installs the multiplayer mod and sets everything up. Your games then sit on Home, each with a
Play button and its own settings page. You never deal with each recomp's installer, folders or config files.

## Games

| Game | Recomp | Multiplayer mod |
|---|---|---|
| Mario Kart World | [mkw-recomp](https://github.com/adriadam10/mkw-recomp) | MKWMP |
| Star Fox | [SpaceAnimalsRecomp](https://github.com/InfinityMP/SpaceAnimalsRecomp) | [SpaceAnimalsMP](https://github.com/InfinityMP/SpaceAnimalsMP) |
| Mario Tennis Fever | [mtf-recompiled](https://github.com/InfinityMP/mtf-recompiled) | [MTFRecompMP](https://github.com/InfinityMP/MTFRecompMP) |
| Need for Speed Underground 2 | [Overbright](https://github.com/InfinityMP/overbright) | built in |

Mario Kart World comes first; the others follow.

## What it does

- **One sign-in for every game.** The launcher opens on Sign in with Discord, which the Infinity network needs for
  online play. Every Infinity mod then finds the same account: pick Online in a game and it takes a seat as you, with
  no sign-in of its own.
- **Your server, per game.** Each game plays on Infinity's official server unless you pick another from the list the
  Beholder keeps. A community server, Identity Provider or Beholder is always marked as one.
- **Friends, built in.** One friends list across every game: who's online, what they're playing, requests and
  invitations. Join a friend's game from the sidebar.
- **Install, or use what you have.** Let the launcher install a game into a folder you choose, or point it at an
  install you already have: one made by [Recomp Launcher](https://github.com/elripalda/RecompLauncher), by the recomp's
  own start screen, or by hand.
- **Any other recomp too.** Add one that isn't Infinity's: its folder, its program and its launch arguments, with pictures
  picked from [SteamGridDB](https://www.steamgriddb.com). It sits on Home with the others.
- **Compatible with Recomp Launcher.** Games are described with the same `recomplauncher.json` manifest the recomps
  already ship, and installed in the same folder layout. Games you installed with Recomp Launcher show up in Infinity on
  their own; when one needs the Infinity build of its recomp to play online, the launcher says so and swaps it for you.
- **Each game's own page, as a game client's.** Its art, Play in the game's colour, then tabs for the live lobbies,
  the leaderboard (a ranked game's monthly boards too, and all of those the game's own server keeps) and its servers,
  kept fresh while you look.
- **Play goes straight into the game.** Past the recomp's own launcher, online as you on your server: for Mario Kart 8
  Deluxe the launcher takes your seat (waiting in line if the server is full) and hands it to MK8-online's game. The
  caret beside Play opens the recomp's own launcher instead.
- **Recomps and mods up to date.** Infinity's own recomps (InfinityMP on GitHub) and every online mod take their
  latest release; another author's recomp offers its newer ones, marked *support unknown*. Any earlier release can be
  installed again from the game's page, and stays until you take the latest. Every download is checked against
  GitHub's SHA-256.
- **Your files where you keep them.** A recomp spread over several folders (its program, its mods, its data) is told
  apart, per game.
- **The same settings page for every game.** Each recomp's own options, laid out the same way and translated.
- **Ready to play, or says why not.** A checklist shows what's missing and fixes each item with one button.
- **Controller first.** Made for the Steam Deck and the couch, and just as usable with a mouse and keyboard.
- **Light or dark**, or as your computer is.
- **Windows and Linux**, both native.
- **Keeps itself up to date.** A new launcher version shows beside your name; it downloads and checks itself, and
  `infinity-updater` installs it once the launcher closes, in a window that shows each step, then starts it again.
  When GitHub's limit for checking is spent, its release pages are read instead; any version can also be typed in
  Settings > About (a recomp's or mod's on the game's page) and is downloaded straight from that release.
- **Your own file drive.** Point Settings > Online > File drive at a `drive.json` on your own web server, and setting a
  game up downloads its files from there first (see below).

You always supply your own copy of each game. The launcher never downloads games from anywhere but a file drive you
set up yourself, and never asks for keys.

Every download is checked against a SHA-256: a pinned one, or the one GitHub records for each release file.

## File drive

A file drive is a `drive.json` on any web server you run (http is fine at home). It lists, for each game, where the
files its setup asks for are; addresses are relative to the `drive.json` itself:

```json
{
  "format": 1,
  "shared": { "switch.prod-keys": "keys/prod.keys" },
  "games": {
    "ssbu": {
      "game": { "url": "ssbu/Super Smash Bros.zip", "kind": "archive", "path": "Super Smash Bros" },
      "titlekeys": "keys/title.keys"
    },
    "mkw": { "nsp.game": "mkw/base.nsp", "nsp.update": { "url": "mkw/update.nsp", "sha256": "…", "size": 123 } }
  }
}
```

A file is named by the input it is: `game` (the copy), the recipe's own (`prodkeys`, `titlekeys`...), or for a Switch
game `nsp.game` and `nsp.update`. `shared` holds what several games use. `kind` is `file` (the default), `archive`
(unpacked into a folder; `path` names the folder or file in it) or `nsp`; `size` and `sha256` are checked when given.
`infinity-launcher --drive-template` prints one listing every game's inputs to fill in.

Setting a game up then says *Checking file drive…*, downloads what the drive has (resuming a cut download, trying a
dropped connection again) into `<library>/File drive/<game>`, and asks only for what is still missing. A game the drive
does not have is set up as always. `--setup <game> --drive <address>` does the same without a window.

## Download

From [Releases](https://github.com/InfinityMP/Launcher/releases/latest):

- **Windows**: `infinity-launcher-windows-x64.zip`. Unpack it into a folder of its own and run `infinity-launcher.exe`.
- **Linux and Steam Deck**: `infinity-launcher-x86_64.AppImage`. Make it executable and run it; on the Deck, add it to
  Steam as a non-Steam game to play from Game Mode.

After that it keeps itself up to date. Early development: expect rough edges.

### Where it keeps its data

Settings, the games list, logs, caches and downloads go in your user folder (Windows `%LOCALAPPDATA%\Infinity\Launcher`,
Linux `~/.local/share/infinity-launcher`), or, made portable, in a `data` folder beside the launcher. `infinity.ini`
beside the launcher says which (`[data] location = user | portable`, or `folder = <a folder>`); Settings › Data changes
it (the move happens at the next start) and opens the folder. The launcher makes the file when there is none, and no
download brings one: copying a new launcher over an old one keeps yours. Started with
`--data-folder <folder>`, the launcher uses that folder instead.

Games go in the library (`C:\Infinity Library` on Windows, `~/Games/Infinity Library` on Linux). Settings › Data opens
it, or moves it with every game in it to another folder or drive: on the same drive at once; to another, each game is
copied whole and only then removed.

## Building

C++20 with Clang, CMake 3.25+ and Ninja. SDL3 is fetched and checked against its pinned SHA-256 when you configure.
Clone with `--recurse-submodules` (or run `git submodule update --init` after): the tests read `data/games`, the
[game library](https://github.com/InfinityMP/GameLibrary) of the launchers before this one.

**Windows:** [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) (20261020, UCRT). Set `LLVM_MINGW` to its folder.

```powershell
$env:LLVM_MINGW = "C:/llvm-mingw-20261020-ucrt-x86_64"
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
```

**Linux:** clang 19 or newer, plus SDL's build dependencies (X11, Wayland, libdecor, udev, PulseAudio/ALSA headers;
`.github/workflows/ci.yml` lists them for Ubuntu).

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
```

The launcher is `build/<preset>/bin/infinity-launcher`. `--help` lists its options; `--page <id> --shot out.png`
saves a picture of a page, which is how CI checks the UI.

### The games

The launcher has no games built in. They are the apps that developers publish on Infinity: it asks for the list as it starts
and every few hours, takes each file only as the list names it (by its SHA-256), and reads what each app says of its game. An app of a
developer Infinity doesn't vouch for is a community mod: the player is asked before anything of it is installed (without a window,
`--accept-community` says yes). [docs/infinity-manifest.md](docs/infinity-manifest.md) is that format, and
`--check-manifest <infinity.json>` says what is wrong with one.

The last list is kept, with everything the games need from it. Without a connection the launcher has the games of that one, and
on a new computer none until it has asked once.

`--library <folder>` adds the games of a folder, for whoever is making one, in the form of
[InfinityMP/GameLibrary](https://github.com/InfinityMP/GameLibrary), and `--check-library <folder>` says what is wrong with it. The
launchers before this one still take their games from that repository.

### Launcher updates

A release carries, for each system, the program alone and a package that `infinity-updater` installs:
`infinity-launcher-windows-x64.zip` and `infinity-launcher-linux-x86_64.zip`, made by CI from a version tag. The
updater waits for the launcher to close, unpacks the package, puts each file in its place (keeping the old ones until
it is done), runs the release's post-install steps and starts the launcher again; a failure puts every file back.

The steps come from `packaging/update.json`, when a release needs them:

```json
{"format": 1, "version": "0.2.0", "post_install": [
  {"op": "mkdir", "path": "{data}/profiles"},
  {"op": "move", "from": "{data}/cache/old", "to": "{data}/cache/new", "optional": true, "replace": true},
  {"op": "copy", "from": "{install}/defaults", "to": "{data}/defaults"},
  {"op": "remove", "path": "{install}/old.dll"}
]}
```

`{install}` is the launcher's folder and `{data}` its data folder; nothing else can be reached. Steps may run twice
(an update installed again after a failure), so each must do no harm the second time.

Third-party code and its licenses: [third_party/README.md](third_party/README.md).

## License

[GPL-3.0](LICENSE). Parts come from other projects and keep their own notices: the npln core in `third_party/npln` is AGPL-3.0-or-later with additional terms (GPL-3.0 section 13 allows the combination), and its attribution line is shown in Settings > About. Built on NobodyPlaysLonelyNow by anarqz, https://github.com/InfinityMP/NobodyPlaysLonelyNow
