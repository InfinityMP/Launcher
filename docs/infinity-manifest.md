# infinity.json: your multiplayer mod in the Infinity Launcher

The launcher's games come from two places: the [game library](https://github.com/InfinityMP/GameLibrary), and the apps
that developers publish on Infinity. A release of an app carries a file named `infinity.json`. It says which game the
release is for, and what the launcher needs to install and start it. Once Infinity has approved that version, the
launcher shows it by itself, within a few hours or at its next start.

Two kinds of apps can be there:

- **a multiplayer mod** for a recomp that somebody else makes. A game can have several, and the player chooses one.
- **a whole recomp** with its multiplayer built in.

Check your file before you publish it:

```
infinity-launcher --check-manifest infinity.json --app yourapp
```

It says `good:` and what the launcher sees in the file, or what is wrong with it. `--app` is your app's id on Infinity. On
Windows, add ` | more`: without it, the terminal doesn't wait for the answer.

## A mod for a game the launcher has

This is all it needs:

```json
{
  "format": 1,
  "game": "mkw",
  "mod": {
    "id": "mymod",
    "name": "My Mod",
    "mods_dir": "{install}/mods"
  }
}
```

| | |
| --- | --- |
| `format` | `1` |
| `game` | The game's id in the launcher: the name of its folder in the game library. A game marked `soon` there waits for its own app |
| `min_launcher` | The oldest launcher that understands this file. An older one keeps the version it has |
| `mod.id` | The mod's folder. The release's archive is that folder, or holds it. Each mod of a game has another one |
| `mod.name` | Its name, as players see it |
| `mod.mods_dir` | Where the folder goes: a folder inside `{install}/` or `{data}/`. For a game that has a mod in the library, it is where that one goes, whatever you write |
| `mod.launch_args` | Added to the game's arguments, as `["--mod", "mymod"]` |
| `mod.needs_rebuild` | `true` when the mod changes the game's code, so that the game is built again with it |
| `mod.online` | For a mod with a settings file of its own: `settings` is that file, and `server_key`, `identity_key`, `beholder_key` and `name_key` say what each of the four is called in it. The launcher writes the server the player chose there, and their gamertag. `""` leaves one out |

Beside `mod` it can have `online_options` (the mod's own options, written as a `recomplauncher.json` writes them),
`rooms`, `sdk`, `track_records`, `mastery` and `soon_tabs`, as in the game library. Everything else about the game stays
as the library has it: the file changes nothing of the recomp it is for.

In the archive, `mod.json` can list files in `"keep"`: those stay as the player has them when the mod is updated.

## A mod for a game the launcher does not have

It describes the game too, with the fields of the game library's `infinity.json`, and the recomp's whole
[`recomplauncher.json`](https://recomplauncher.com/schema/recomplauncher.json) in `recomp`:

```json
{
  "format": 1,
  "game": "mygame",
  "name": "My Game",
  "about": "What the project is, in a sentence or two.",
  "repo": "somebody/mygame-recomp",
  "version": "1.4.0",
  "packages": {
    "windows-x64": [{
      "repo": "somebody/mygame-recomp", "tag": "v1.4.0", "name": "mygame-1.4.0-windows-x64.zip",
      "size": 73400320, "sha256": "…"
    }]
  },
  "recomp": {
    "format": 1,
    "name": "My Game",
    "repo": "somebody/mygame-recomp",
    "start": { "program": ["mygame.exe", "mygame"] }
  },
  "mod": { "id": "mymod", "name": "My Mod" }
}
```

`packages` names the exact files of the recomp that the mod was made for. Those are what the launcher installs. It doesn't
move on to a newer recomp by itself: that comes with your next version. A player can still pick another one, and is told that
nobody checked it.

A recomp that builds the game from the player's copy says so in `recomp.prepare`, with the files it leaves in `done`. One
without `prepare` is ready once it is unpacked.

## A whole recomp

The same without `mod`, and without `repo`, `version` and `packages`: those are the release's own. `files` says how an
archive is unpacked, when that is not the usual way:

```json
{
  "format": 1,
  "game": "mygame",
  "name": "My Game",
  "version_file": "VERSION",
  "files": { "windows-x64": { "strip": "*/", "avx2": true } },
  "recomp": { "format": 1, "name": "My Game", "start": { "program": ["mygame.exe", "mygame"] } }
}
```

| | |
| --- | --- |
| `strip` | A folder in the archive whose contents are unpacked. `*/` is its one top folder |
| `avx2` | `true` when that file needs a processor with AVX2 |

`version_file` is a file that holds the recomp's version. With it the launcher knows what a player has installed.

A game that the library has goes to the app the library has it from. A whole recomp from any other app needs a `game` of its
own. Of two apps with the same new `game`, the one that was approved first has it.

## Rules

Some things are never taken from the file: which app it is, its version, and its files with their SHA-256. They come
from the release Infinity approved. `id`, `server_game`, `channel`, `known_repos`, `accepted_repos`, `mod.app`,
`mod.version` and `mod.asset` are left out, whatever the file has there.

- The file is plain JSON in UTF-8, without a byte order mark and without comments. It has at most 128 KB and no key twice.
- No text in it leads out of a folder with `..`, and none is a place on one PC, such as `C:/Games`.
- A program is one of the game's own: a file in its folder, or in `{install}/` or `{data}/`.
- What the launcher writes in (`mod.online.settings`, `setting_defaults`, `server_file`, `player_folder`, the list in `mods`)
  is in `{install}/`, in `{data}/` or in a folder of the game's settings, such as `{appdata}/MyGame/`. It is never right in
  the player's own folder, `{home}`.
- `launch_adapter` is only for the games the launcher has a part of its own for.
- The player's account stays with the launcher and the mods of the game library. Your mod signs players in with the
  [Infinity SDK](https://github.com/InfinityMP/infinity-sdk).

Infinity's site holds a release to the same rules when you enter it. To change the file, make a new version with new
files: a file that was approved once doesn't come a second time.
