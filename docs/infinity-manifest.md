# infinity.json: your game or mod in the Infinity Launcher

The launcher has no games of its own. Its games are the apps that developers publish on Infinity: a release of an app
carries a file named `infinity.json`, which says what the launcher needs to install and start it. Which game it is for is the
SteamGridDB number that you give with the app on Infinity's site.
Versions are approved by themselves for now, so once you have entered one, the launcher shows it by itself, within a few hours or at
its next start. Without a connection it shows the last list it had.

Infinity vouches for some developers. The app of anybody else is a **community mod**: the launcher says so beside its authors, and asks
the player before it installs it for the first time. It asks again if the app goes to another developer.

Every app describes its game whole, so no app depends on what another developer publishes. It is one of these:

| | What `infinity.json` has | What the release has |
| --- | --- | --- |
| **A recomp with a mod** | `mod`, `recomp`, and the recomp's `repo`, `version` and `packages` | `infinity.json` and the mod's archive |
| **A recomp of your own** with its multiplayer built in | `recomp` | `infinity.json` and the recomp's file for each system |
| **A recomp somebody else publishes**, with its multiplayer built in | `recomp`, and its `repo`, `version` and `packages` | `infinity.json`, and no file for a system |

The release's own repository is the one you enter on Infinity's site. The launcher takes the mod's files, or your recomp's, from
there, and never from a name in the file.

Each version needs new files. A release with the same archive as an earlier version isn't taken, even when only `infinity.json`
has changed.

Check your file before you publish it:

```
infinity-launcher --check-manifest infinity.json --app yourapp
```

It says `good:` and what the launcher sees in the file, or what is wrong with it, against the apps that are on Infinity's list
now. `--app` is your app's id on Infinity. The file of `texts`, if there is one, is looked at too, beside `infinity.json`. On
Windows, add ` | more`: without it, the terminal doesn't wait for the answer.

## A recomp with a mod

```json
{
  "format": 1,
  "name": "My Game",
  "about": "What the project is, in a sentence or two.",
  "repo": "somebody/mygame-recomp",
  "version": "1.4.0",
  "packages": {
    "windows-x64": [{
      "repo": "somebody/mygame-recomp", "tag": "v1.4.0", "name": "mygame-1.4.0-windows-x64.zip",
      "size": 73400320, "sha256": "…", "strip": "", "avx2": false
    }]
  },
  "recomp": {
    "format": 1,
    "name": "My Game",
    "repo": "somebody/mygame-recomp",
    "start": { "program": ["mygame.exe", "mygame"] }
  },
  "mod": {
    "id": "mymod",
    "name": "My Mod",
    "repo": "you/mymod",
    "mods_dir": "{install}/mods"
  }
}
```

| | |
| --- | --- |
| `format` | `1` |
| `name` | The game's name, as players see it |
| `min_launcher` | The oldest launcher that understands this file. An older one keeps the version it has |
| `repo` | The recomp's repository on GitHub |
| `version` | The recomp's version, whose files `packages` names |
| `packages` | The exact files of the recomp that the launcher installs, below |
| `recomp` | The recomp's whole [`recomplauncher.json`](https://recomplauncher.com/schema/recomplauncher.json): how it is set up from the player's copy, how it starts, its options and its folders. A recomp that builds the game says so in `recomp.prepare`, with the files it leaves in `done`. One without `prepare` is ready once it is unpacked. With `keeps_copy`, the setup runs after every update of the recomp or its mod too, without the arguments that name the player's files: it must build again what the update changed, and end with 0 at once when that is nothing. An option of `prepare` with neither a `license` nor `required` is a switch on the game's page, on at first unless its `default` is `false` |
| `mod` | The mod that this release has, below |

**`packages`** has a list of files for each system: `windows-x64`, `linux-x64` or `linux-arm64`. Of several, the first that runs on
the computer is taken. Each has its `repo`, `tag`, `name`, `size` and `sha256`, in small letters. `avx2` is `false` for a file that runs on a
processor without AVX2: without it, the launcher takes the file as one that needs AVX2. `strip` is a folder in the archive whose
contents are unpacked, and `*/` is its one top folder. A name that ends in `.AppImage` is an AppImage.

Those files are what Infinity lists with your version, so a newer recomp comes with your next version. The launcher updates it
together with the mod when both repositories are of one GitHub account. The recomp of another account moves on when the player says
so. A player can still pick another version, and is told that it may not work online.

**`mod`** says how the release's archive is installed over the recomp:

| | |
| --- | --- |
| `id` | The mod's folder. The archive is that folder, or holds it. Each mod of a recomp has another one |
| `name` | Its name, as players see it |
| `repo` | The mod's own repository on GitHub. It has to be the one your release is from |
| `mods_dir` | Where the folder goes: a folder inside `{install}/` or `{data}/` |
| `launch_args` | Added to the game's arguments, as `["--mod", "mymod"]` |
| `needs_rebuild` | `true` when the mod changes the game's code, so that the game is built again with it |
| `online` | For a mod with a settings file of its own: `settings` is that file, and `server_key`, `identity_key`, `beholder_key` and `name_key` say what each of the four is called in it. The launcher writes the server the player chose there, and their gamertag. `""` leaves one out |

`online_options`, beside `mod`, has the mod's own options, written as a `recomplauncher.json` writes them. In the archive,
`mod.json` can list files in `"keep"`: those stay as the player has them when the mod is updated.

## A recomp with its multiplayer built in
**Of your own**, it leaves out `mod`, and `repo`, `version` and `packages` too: they are the release's own. `files` says how a file
is unpacked, when that is not the usual way. Here `avx2` is `true` for a file that needs it:

```json
{
  "format": 1,
  "name": "My Game",
  "version_file": "VERSION",
  "files": { "windows-x64": { "strip": "*/", "avx2": true } },
  "recomp": { "format": 1, "name": "My Game", "start": { "program": ["mygame.exe", "mygame"] } }
}
```

**That somebody else publishes**, it is the first example without `mod`, and `packages` names that recomp's files. Your release then
has `infinity.json` and no file for a system.

## What else a game can say

All of it is optional:

| | |
| --- | --- |
| `about` | What the project is, in a sentence or two: the launcher announces a new game with it, when Infinity knows its developer |
| `credits` | Who made the recomp, as they call themselves. Without it, the owner of its repository. Shown in that announcement |
| `short_name` | A shorter name, where the whole one doesn't fit |
| `stage` | `beta` marks a game whose online play is still being made. Without it, or with `released`, nothing is marked |
| `accent` | The game's colour, `#rrggbb` |
| `tile_seed` | The colours of its tile while it has no picture, `#0` to `#7` |
| `version_file` | A file that holds the recomp's version. With it the launcher knows what a player has installed |
| `channel` | `official`: the recomp as its own authors publish it. `fork`: a build of your own of somebody's recomp, whose repository is the first of `known_repos` and is named with the game |
| `accepted_repos` | Other repositories (`owner/name`) whose installs are this recomp too, such as its old name. The launcher uses such an install as it is |
| `known_repos` | Other repositories whose installs are this game, but not this recomp. The launcher puts the files of `packages` in such an install first |
| `disk_bytes`, `memory_bytes`, `setup_minutes`, `update_minutes` | What a setup takes |
| `rooms`, `sdk`, `track_records`, `mastery`, `soon_tabs` | What its page shows of its online play |
| `other_servers` | Where the game plays besides Infinity's servers, below |
| `connect` | How players meet without a server, below |
| `mods` | The mods a player adds to the game, below |
| `tasks` | Programs of the game's own that a player can run, below |
| `options`, `key_bindings` | More options than `recomp` has, and the keys a player can choose |
| `nup_copy` | For a Switch 2 game whose setup takes `.nup` files: what each one holds. `title_id` is the base game's, and `inputs` has the versions in each of the setup's inputs: `{ "title_id": "0400380020056000", "inputs": { "game": [0, 65536] } }` for the base game and its update in one file, `{ "game": [0], "update": [65536] }` for one each. The launcher then joins or splits the player's files, whichever way they have them |
| `texts` | Its words in other languages, below |

Its pictures come from the SteamGridDB number that you give with the app on Infinity's site.

### Other servers

A game that also plays elsewhere than on Infinity's servers says so with `other_servers`, and its page has the **Servers** tab: Infinity's
servers, then these. One of the game's own settings picks between them, and the launcher writes that setting. The launcher knows none of
these servers: everything that it does for one is here.

```json
"other_servers": {
  "setting": "network",
  "infinity": "infinity",
  "list": [
    {
      "value": "another",
      "name": "Another Network",
      "env": { "GAME_SERVER": "play.example.com", "GAME_TICKET_FILE": "{ticket_file}" },
      "sign_in": {
        "page": "https://example.com/launcher?port={port}&state={state}",
        "account_page": "https://example.com/account",
        "refresh": "https://api.example.com/session",
        "sign_out": "https://api.example.com/session/end",
        "ticket": "https://api.example.com/ticket",
        "ticket_format": "{account}|{name}|{expires}",
        "ticket_file": "{install}/config/online.ticket"
      }
    },
    { "value": "off", "offline": true }
  ]
}
```

| | |
| --- | --- |
| `setting` | The `id` of a setting in `recomp` or `options`, kept in a file of the game's |
| `infinity` | The value a choice of it has for Infinity's servers |
| `since` | The recomp's first version with that setting. An older one installed is not offered the others |
| `list` | 1 to 8 others, each with the `value` of a choice, and its `name` or `"offline": true` for no server at all |
| `env` | On one of `list`: what the game's environment has while it is picked, over `start`'s. `{ticket_file}` is the sign-in's file |
| `env_offline` | Instead of `env`, when there is no ticket. Without it the game starts as `start` says |
| `sign_in` | The player's account there, below. Without it, the launcher asks for none |

A `name` has at most 40 signs of plain ASCII, without "Infinity", "official" or what looks like them ("lnf1nity"), and no space at its ends nor two in a row. `sign_in` works as follows. Every address is on `https://`,
of a server by its name and not its number. The session is this app's alone: another app with the same service has the player sign in again.

1. The launcher opens `page` in the player's browser, with a port of this computer for `{port}` and a random text for `{state}`. The page
   comes back to `http://127.0.0.1:{port}/callback` with that `state`, and a `refresh_token` or an `error_description`.
2. It asks `refresh` for a session: a POST of `{"refresh_token": "…"}`, answered with `access_token`, `refresh_token` (the next one) and
   `expires_in` in seconds. The refresh token is kept in the system's protected store. An answer of 400 or 401 with the `error`
   `invalid_grant` ends the session.
3. At each start of the game, and while it runs, it asks `ticket` for one: a POST with the access token as the bearer. The answer is the
   ticket as a JSON text, or an object that has it in `ticket_key`. It is written to `ticket_file`, in `{install}/` or `{data}/`,
   whose name ends in `.ticket` and has no `:`, and removed once the player is signed out.
4. As the player signs out, `sign_out` is sent a POST with the access token.

`ticket_format` says what is in a ticket: `{name}` is shown as the player's name, and a new ticket comes at half of its life, from
`{issued}` (or now) to `{expires}`, in seconds since 1970. Without it, a new one comes every 5 minutes. `headers` are sent with each
request, for a service that needs a public key: nothing secret, as anyone can read this file. `account_page` and `sign_out` can be left out.

While one of these servers is picked, the Lobbies tab says that lobbies are only available on Infinity's servers. Launchers before 0.4.12
ignore `other_servers`.

### Without a server

A game whose players can meet directly says how with `connect`. The arrow beside **Play** then has **Host a match** and **Join by address**,
each for that start only.

```json
"connect": {
  "host": { "env": { "GAME_PLAY": "host" }, "help": "The game copies your room code. Give it to your friends." },
  "join": { "env": { "GAME_PLAY": "{address}" }, "help": "Ask the host for their room code or address." }
}
```

Each of the two can be left out. One has `env`, which goes over `start`'s, `args`, which go after its, or both. `{address}` is what the player
typed: letters, digits and `. : - _ [ ]`, at most 100 of them, its spaces taken out. `help` says what to do next in the game. The launcher
says itself that the others can see the player's IP address. Such a start uses no server and no sign-in, whatever server is picked.

### The player's mods

With `mods`, the game's page has the **Mods** tab: it finds mods on GameBanana, installs them or an archive from the disk, turns them on
and off, and removes them. Each mod is a folder in the game's mods folder.

```json
"mods": {
  "dir": "{install}/mods",
  "gamebanana": 6498,
  "markers": ["fighter", "ui", "sound"],
  "hidden": ["own-folder", "*.old"],
  "refused_files": ["*.nro"],
  "changed_file": "{install}/dump/apply_pending",
  "list": {
    "file": "{mods}/mods.json",
    "style": "json",
    "key": "mods",
    "enabled": "enabled",
    "order": "order",
    "copy": "{mods}/mods.json.bak",
    "origin": { "id": "gamebanana", "file_id": "file_id", "name": "title", "author": "author" }
  }
}
```

| | |
| --- | --- |
| `dir` | The mods folder, inside `{install}/` or `{data}/`. A game with `mod` has that mod's `mods_dir` |
| `gamebanana` | The game's number on GameBanana. Without it, mods come from archives only |
| `markers` | The folders and files a mod has at its top, one of them at least. The launcher finds the mod in an archive by them |
| `hidden` | Folders in it that are the game's own: not shown, never changed. `*` is any run of signs |
| `refused_files` | Files that the game can't take from an archive alone, or that no mod has. An archive with one anywhere in it is not installed, and the player is told which file it was |
| `changed_file` | An empty file that the launcher makes with every change, for a game that takes its mods over as it starts |
| `list` | The game's file of the mods that are on, `{mods}` the mods folder. Without it, every mod loads |

`style` says how that file is written:

| | |
| --- | --- |
| `value` | One `key` in `section` of an ini file, or of a TOML one: `mods = a, b`. The usual one |
| `per-mod` | A line for each mod: `a=1`, `b=0` |
| `lines` | A folder on each line, `-b` for one that is off |
| `json` | An object under `key`, with an object for each mod under its folder's name, whose `enabled` is true or false. A mod without it is off |

For `json`, `order` is the key of a list of the folders, the last one winning. `copy` is a second copy that the game reads when the first
is damaged; the launcher writes both. `origin` says under which keys a mod's entry has what is known of it: `id`, `name`, `author`, `version`,
`category`, `license`, `url`, `file_id`, `file_name`, `thumb_url`. Without `origin`, the launcher puts a file `.gamebanana/info.json` in the
mod's folder, so give it when your game compares the files of its players' mods. Every key that the launcher doesn't know stays as it is.

Launchers before 0.4.14 don't know `json`, `hidden`, `refused_files` and `changed_file`, and would write a `json` list as an ini file: an app
with one has `"min_launcher": "0.4.14"`.

### Folders to open

`actions` in `recomp`, as a `recomplauncher.json` has them: `{ "id": "logs", "label": "Open the logs folder", "open": "logs" }` opens the folder
of that name in `folders`, from the **Installation** tab. `logs` and `saves` are named in the player's language. Other kinds of actions are
left out.

### Programs to run

`tasks` are 1 to 8 programs of the game's own, such as an importer. Each is a row of the **Installation** tab once the game is set up. While
one runs the game can't start, and the player sees the last lines it printed when it ends. It is done when it ends with 0.

```json
"tasks": [
  {
    "id": "faces",
    "label": "Import faces",
    "help": "Your own faces, in the game from its next start",
    "program": ["tools/python/python.exe", "import-faces.sh"],
    "args": ["-X", "utf8", "{install}/tools/faces.py", "import"],
    "choices": [
      { "id": "pc", "label": "Find them on this PC" },
      { "id": "file", "label": "From a file", "args": ["{file}"], "file": { "extensions": ["dat", "ffsd"] } }
    ]
  }
]
```

`program` has candidates as `start` has them, and the launcher takes the first that is there: on Windows an `.exe`, elsewhere anything but one.
A `.bat` or `.cmd` is refused, since Windows would read the name of a player's file as commands. It starts in `{install}`, with `env` if it
has one. With `choices`, 1 to 6, the player picks one first, whose `args` go after the task's. One with `file` asks for a file with one of those
endings, which takes the place of `{file}`. What it prints is UTF-8.

Launchers before 0.4.15 ignore `connect` and `tasks`.

## Words in other languages

`infinity.json` is in English. The game's words in other languages are one more file of the same release, which
`infinity.json` names:

```json
"texts": { "name": "infinity-texts.json", "size": 41236, "sha256": "…" }
```

```json
{
  "pt-BR": {
    "game.about": "O que o projeto é, em uma ou duas frases.",
    "resolution": "Resolução",
    "resolution.help": "Mais alta é mais nítida, e pede mais do computador.",
    "resolution.choice.0": "Automática",
    "group.video": "Vídeo"
  }
}
```

| Key | What it is |
| --- | --- |
| `game.about` | `about` |
| `<setting id>` | The name of an option, or of an action of `key_bindings` |
| `<setting id>.help` | Its help |
| `<setting id>.choice.<n>` | The name of a choice, `0` the first. Numbers, sizes, names and "Off" / "On" need none |
| `group.<group id>` | The name of a category |
| `connect.host.help`, `connect.join.help` | The `help` of `connect` |
| `task.<id>`, `task.<id>.help`, `task.<id>.<choice id>` | The name of a task, its help, and a choice's name |
| `activity.<key>` | What a player does in the game, for their friends: `In a crew room ({members}/{of})` |
| `notice.<key>` | What a player calls their friends for: `{player} called for help in a raid. Join in!` |

The last two are for what a mod tells Infinity while it runs: a key, and at most four numbers. They are one line of at most 100 letters,
with `{player}` and the numbers' names where those go. Infinity shows no other words for them, so each is under `"en"` too, the only texts
that need an English one here.

The languages are `ar`, `ca`, `de`, `es`, `es-419`, `eu`, `fr`, `gl`, `id`, `it`, `ja`, `ko`, `nl`, `pl`, `pt`, `pt-BR`, `ru`,
`th`, `tr`, `uk`, `vi`, `zh-Hans` and `zh-Hant`. What a language lacks is shown in English. The file has at most 2 MB, a key at
most 200 bytes and a text at most 4000. Its SHA-256 is in `infinity.json`, so it belongs to that version: a changed text needs a new version. The
keys of `online_options` go in the same file.

## Several apps for one game

Any number of apps can be for one game: mods, recomps, or recomps with a mod. Those with the same SteamGridDB number are one game in
the launcher, and its page lets the player choose which to play with. None of them has the game before the others. A new player is
offered the first on Infinity's list, and picks another when adding the game or later on its page.

- **Mods for the same recomp** (the `repo` that each names) share one installation. The mod a player leaves is put away with its
  settings, and comes back when it is chosen again. As they are in one place, each has another folder, the `id` in `mod`: of two
  with the same one, only the first on the list is taken.
- **Another recomp** is installed beside the one the player has, in a folder of its own, and each keeps what it had. A recomp with
  its multiplayer built in always has its own.

The game's name, colours and texts are those of the app it is played with.

When an app is no longer listed, whoever plays with it keeps it as it is, and nobody new gets it.

## Rules

Some things are never taken from the file: which app it is, its version, and its own files with their SHA-256. They come
from the release on Infinity's list. `id`, `server_game`, `mod.app`, `mod.version` and `mod.asset` are left out, whatever the
file has there.

- The file is plain JSON in UTF-8, without a byte order mark and without comments. It has at most 128 KB and no key twice.
- No text in it leads out of a folder with `..`, and none is a place on one PC, such as `C:/Games`.
- A program is one of the game's own: a file in its folder, or in `{install}/` or `{data}/`.
- What the launcher writes in (`mod.online.settings`, `setting_defaults`, `server_file`, `player_folder`, the list in `mods`)
  is in `{install}/`, in `{data}/` or in a folder of the game's settings, such as `{appdata}/MyGame/`. It is never right in
  the player's own folder, `{home}`.
- `launch_adapter` is only for the apps the launcher has a part of its own for.
- The player's account stays with the launcher, and with the few mods that were in it before games came as apps. Your mod
  signs players in with the [Infinity SDK](https://github.com/InfinityMP/infinity-sdk).

Infinity's site holds a release to the same rules when you enter it. To change the file, make a new version. A file for a
system that was listed once doesn't come a second time, except a recomp that `packages` names: several versions can name the
same one.
