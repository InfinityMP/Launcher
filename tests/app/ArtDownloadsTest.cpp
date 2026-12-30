// A game's pictures kept no larger than they are drawn.
#include <doctest/doctest.h>

#include <chrono>
#include <optional>
#include <string>
#include <thread>

#include <SDL3/SDL.h>

#include "app/ArtDownloads.h"
#include "app/RemotePictures.h"

using namespace infinity;

namespace {

std::string Png(int w, int h) {
    SDL_Surface *s = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    SDL_FillSurfaceRect(s, nullptr, SDL_MapSurfaceRGBA(s, 200, 100, 50, 128));
    SDL_IOStream *io = SDL_IOFromDynamicMem();
    SDL_SavePNG_IO(s, io, false);
    std::string out(static_cast<const char *>(SDL_GetPointerProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, nullptr)), static_cast<size_t>(SDL_GetIOSize(io)));
    SDL_CloseIO(io);
    SDL_DestroySurface(s);
    return out;
}

} // namespace

TEST_CASE("a picture is kept as it came, or made smaller, whole and as it was") {
    const std::string small = Png(300, 450);
    CHECK(app::FitPicture(small, 600, 900) == small);
    CHECK(app::FitPicture("not a picture", 600, 900).empty());
    CHECK(app::FitPicture("", 600, 900).empty());
    const std::string fitted = app::FitPicture(Png(2000, 500), 800, 400);
    SDL_Surface *s = app::DecodePicture(fitted);
    REQUIRE(s);
    CHECK(s->w == 800);
    CHECK(s->h == 200);
    const auto *p = static_cast<const uint8_t *>(s->pixels) + 100 * s->pitch + 400 * 4;
    CHECK(p[0] == doctest::Approx(200).epsilon(0.02));
    CHECK(p[3] == doctest::Approx(128).epsilon(0.02)); // what it lets through stays
    SDL_DestroySurface(s);
}

TEST_CASE("pictures from anywhere but SteamGridDB are not asked for, and the lot is not whole") {
    app::ArtDownloads downloads("nowhere");
    CHECK_FALSE(downloads.Take());
    downloads.Ask({{"cover", "https://example.com/a.png"}});
    std::optional<ui::IArtDownloads::Lot> lot;
    for (int i = 0; i < 1000 && !(lot = downloads.Take()); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    REQUIRE(lot);
    CHECK_FALSE(lot->whole);
    CHECK_FALSE(downloads.Take());
    CHECK(downloads.Accent("https://example.com/a.png") == 0);
}
