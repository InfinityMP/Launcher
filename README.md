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

Mario Kart World comes first; the others follow.

## What it does

- **One sign-in for every game.** The launcher opens on Sign in with Discord, which the Infinity network needs for
  online play. Every Infinity mod then finds the same account.
- **Friends, built in.** One friends list across every game: who's online, what they're playing, requests and
  invitations. Join a friend's game from the sidebar.
- **Install, or use what you have.** Let the launcher install a game into a folder you choose, or point it at an
  install you already have: one made by [Recomp Launcher](https://github.com/elripalda/RecompLauncher), by the recomp's
  own start screen, or by hand.
- **The same settings page for every game.** Each recomp's own options, laid out the same way and translated.
- **Ready to play, or says why not.** A checklist shows what's missing and fixes each item with one button.
- **Controller first.** Made for the Steam Deck and the couch, and just as usable with a mouse and keyboard.
- **Windows and Linux**, both native.

You always supply your own copy of each game. The launcher never downloads games or asks for keys.

Every download is checked against a SHA-256 pinned in the launcher, and launcher releases are signed. A supported
recomp or mod version changes only with a new launcher release.

## Status

Early development. Nothing to download yet.

## Building

C++17, CMake and Ninja; SDL3 and Dear ImGui. Build instructions will come with the first code.

## License

[GPL-3.0](LICENSE). Parts come from MIT-licensed projects and keep their own notices.
