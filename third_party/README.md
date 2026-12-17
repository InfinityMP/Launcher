# Third-party code

| What | Where | Version | License |
|---|---|---|---|
| Dear ImGui | `third_party/imgui` | 1.91.9, as [mkw-recomp](https://github.com/adriadam10/mkw-recomp) v0.1.26 ships it, with its text patches (marked `mkw-recomp:` in `imgui_draw.cpp`) | MIT (`LICENSE.txt`) |
| UI kit | `src/ui/kit` | mkw-recomp v0.1.26 `runtime/ui/kit` | MIT (`src/ui/kit/LICENSE`) |
| Nunito | `src/ui/fonts` | as mkw-recomp v0.1.26 | SIL OFL 1.1 (`src/ui/fonts/LICENSE-Nunito.txt`) |
| npln core (C) | `third_party/npln` | [mkwmp](https://github.com/anarqz/mkwmp) `npln/mod-core/src` at f743dc2: the Identity Provider API, HTTP, secrets and the shared Infinity account store | GPL-3.0 (`third_party/npln/LICENSE`) |
| qrcodegen | `third_party/npln/third_party` | as the npln core ships it | MIT |
| stb_image | `third_party/stb` | v2.30 from [nothings/stb](https://github.com/nothings/stb) @ 048d2aa5, as mkw-recomp ships it, unchanged: the JPEG and PNG decoders of the mods' preview pictures | MIT or public domain (both texts at the end of the file) |
| SDL3 | fetched at configure time | 3.4.18, SHA-256 pinned in `cmake/Dependencies.cmake` | zlib |
| doctest | fetched at configure time (tests only) | 2.4.12, SHA-256 pinned | MIT |

Files taken from elsewhere say so in their header. Changes to vendored code stay small and are marked.
