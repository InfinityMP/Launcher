# Third-party code

| What | Where | Version | License |
|---|---|---|---|
| Dear ImGui | `third_party/imgui` | 1.91.9, as [mkw-recomp](https://github.com/adriadam10/mkw-recomp) v0.1.26 ships it, with its text patches (marked `mkw-recomp:` in `imgui_draw.cpp`) | MIT (`LICENSE.txt`) |
| UI kit | `src/ui/kit` | mkw-recomp v0.1.26 `runtime/ui/kit` | MIT (`src/ui/kit/LICENSE`) |
| Key binding rules, key names and their translations | `src/core/games/KeyBindings.cpp`, `src/ui/host/InputNames.cpp`, `src/ui/pages/BindingsView.cpp`, the `bind.` and `key.` texts of `data/i18n` and the `bind_` ones of `data/games/mkw` | mkw-recomp v0.1.26 `runtime/input`, `runtime/ui/menu/binds_page.cpp` and `i18n/ui` | MIT (Copyright (c) 2026 Adrià; `src/ui/kit/LICENSE`) |
| Nunito | `src/ui/fonts` | as mkw-recomp v0.1.26 | SIL OFL 1.1 (`src/ui/fonts/LICENSE-Nunito.txt`) |
| npln core (C) | `third_party/npln` | [NobodyPlaysLonelyNow](https://github.com/InfinityMP/NobodyPlaysLonelyNow) `mod-core/src` at d6d4bf1: the Identity Provider API, HTTP, secrets, the shared Infinity account store and the check of an Ed25519 signature | AGPL-3.0-or-later with additional terms (`third_party/npln/LICENSE`, `third_party/npln/ADDITIONAL-TERMS.md`); its attribution line is shown in Settings > About |
| qrcodegen | `third_party/npln/third_party` | as the npln core ships it | MIT |
| stb_image | `third_party/stb` | v2.30 from [nothings/stb](https://github.com/nothings/stb) @ 048d2aa5, as mkw-recomp ships it, unchanged: the JPEG and PNG decoders of the mods' preview pictures | MIT or public domain (both texts at the end of the file) |
| SDL3 | fetched at configure time | 3.4.18, SHA-256 pinned in `cmake/Dependencies.cmake` | zlib |
| doctest | fetched at configure time (tests only) | 2.4.12, SHA-256 pinned | MIT |
| libarchive | fetched at configure time, linked statically | 3.8.11, SHA-256 pinned: reads the ZIP, RAR 4/5 and 7z archives of mods and games (no writing, crypto, iconv, ACL or xattr) | BSD-2-Clause |
| zlib | fetched at configure time, linked statically | 1.4, SHA-256 pinned: libarchive's Deflate | zlib |
| liblzma (xz) | fetched at configure time, linked statically | 5.8.5, SHA-256 pinned: libarchive's LZMA, LZMA2 and XZ | 0BSD |
| nstool | downloaded by the launcher the first time a player gives NSP files (`src/core/games/NspExtractor.cpp`), run as a program of its own | 1.9.2 from [jakcron/nstool](https://github.com/jakcron/nstool), SHA-256 pinned: opens the NSP files with the player's own keys | MIT |
| RAR 4 test archives | `tests/fixtures/archives/rar4*.rar` | libarchive 3.8.11 `libarchive/test/test_read_format_rar*.rar.uu`, decoded (`tools/fixtures/make_archives.py`) | BSD-2-Clause |
| Need for Speed Underground 2's pictures | `data/games/overbright/art/` | SteamGridDB: cover 43800 and logo 2845 by EthanBB, square 458490 by thatRdude, hero 137838 by Snakerov; scaled and cropped | the game's artwork and logo are Electronic Arts' |

Files taken from elsewhere say so in their header. Changes to vendored code stay small and are marked.

## Code ported from other projects

| What | Where | From | License |
|---|---|---|---|
| OpenSmash's complete save: where things are in Super Smash Bros. Ultimate 13.0.5's save, the masks, when a save is left alone | `src/core/games/adapters/OpenSmash.{h,cpp}` | [OpenSmash-Ultimate](https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate) v0.6.3 `OpenSmash.Core/CompleteSave.cs` (itself a port of SSBU Arena's), rewritten in C++ | GPL-3.0-or-later |
| An account of another service (a sign-in in the browser, the session, the ticket): how the session is renewed, kept and given up | `src/core/games/WebAccount.{h,cpp}` | [OpenSmash-Ultimate](https://github.com/OpenSmash-Ultimate/OpenSmash-Ultimate) at `29ecfcc5`, `OpenSmash.Core/Account.cs` and `OnlinePass.cs`, rewritten in C++ | GPL-3.0-or-later |
| A picture's accent colour | `src/core/games/Accent.{h,cpp}` | the Infinity portal's `src/art.rs` (InfinityMP), rewritten in C++ | the project's own |
| The .nup package: how it is laid out, read, joined, split and checked against what it was made of | `src/core/games/NupPackage.{h,cpp}` | [nupmngr](https://github.com/anarqz/nupmngr) `nupmngr.py`, Copyright (c) 2026 anarqz, rewritten in C++ | MIT |

## Behaviour replicated from other projects

A recomp whose own launcher does something only from its window gets an additional setup in this launcher that does
the same (`src/core/games/adapters`). No code is copied; each one follows its project's behaviour, says so in its header
and names the files it follows.

| What | Where | Follows | License |
|---|---|---|---|
| MK8-online's "Play on Infinity": the seat on the chosen server, the game server's address and ticket checks, which build plays and what keeps it offline, the game supervisor's request | `src/core/games/adapters/Mk8Online.{h,cpp}` | [MK8-online](https://github.com/Vnnc1/MK8-online) branch `fix-chore` (Infinity online by anarqz/InfinityMP and contributors): `apps/launcher/src/infinity/seat.rs`, `server.rs`, `game_session.rs`, `main.rs`, `installer_linux.rs`, `crates/installer/src/{mii,ctgp,mii_native}.rs`, `crates/build-manager/src/supervisor.rs` | GPL-3.0-or-later |
