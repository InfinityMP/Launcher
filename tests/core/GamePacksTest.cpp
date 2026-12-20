// The game library: the one built in, one downloaded beside it and put in place at the next start, and what goes wrong
// on the way leaving the launcher with the games it had.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include <miniz.h>

#include "app/EmbeddedData.h"
#include "core/games/GamePackUpdates.h"
#include "core/games/GamePacks.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string Manifest() { return R"({"format":1,"name":"T","repo":"a/b","start":{"program":["t.exe"]}})"; }
std::string Profile(const std::string &id, const std::string &name) { return R"({"id":")" + id + R"(","name":")" + name + R"(","repo":"a/b"})"; }

using Files = std::map<std::string, std::string>;
Files Game(const std::string &id, const std::string &name) {
    return {{"recomplauncher.json", Manifest()}, {"infinity.json", Profile(id, name)}, {"art/cover.png", "png of " + name}, {"i18n/pt.lang", "a = " + name}};
}

// The published library: what its address answers, by the end of the URL.
class Published final : public system::IDownloader {
  public:
    explicit Published(fs::path dir) : dir_(std::move(dir)) {}
    PackIndex index;
    int zips = 0;
    bool offline_for_zips = false;

    void Add(const std::string &id, const Files &files, const std::string &min_launcher = "") {
        const fs::path zip = dir_ / (id + ".zip");
        fs::remove(zip);
        mz_zip_archive a{};
        REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
        for (const auto &[name, data] : files)
            REQUIRE(mz_zip_writer_add_mem(&a, name.c_str(), data.data(), data.size(), static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION)));
        REQUIRE(mz_zip_writer_finalize_archive(&a));
        mz_zip_writer_end(&a);
        PackIndex::Entry e{id, "https://x/" + id + ".zip", system::Sha256File(zip), fs::file_size(zip), min_launcher};
        for (PackIndex::Entry &old : index.games)
            if (old.id == id) {
                old = e;
                return;
            }
        index.games.push_back(e);
    }
    system::DownloadResult Download(const system::DownloadRequest &r, const ProgressHandler &, const std::atomic<bool> &) override {
        system::DownloadResult out;
        fs::create_directories(r.destination.parent_path());
        if (r.url.ends_with("library.json")) {
            std::ofstream(r.destination, std::ios::binary) << WritePackIndex(index);
        } else {
            ++zips;
            if (offline_for_zips) return out;
            fs::copy_file(dir_ / r.url.substr(r.url.rfind('/') + 1), r.destination, fs::copy_options::overwrite_existing);
            if (system::Sha256File(r.destination) != r.expected_sha256) {
                out.status = system::DownloadResult::Status::HashMismatch;
                return out;
            }
        }
        out.status = system::DownloadResult::Status::Done;
        return out;
    }

  private:
    fs::path dir_;
};

// The built-in library: one game, at revision 5.
PackSet BuiltIn() {
    static const std::string manifest = Manifest(), one = Profile("one", "One (built in)");
    GamePack g;
    g.id = "one", g.files = {manifest, one};
    return PackSet(5, {g});
}

std::string NameOf(const PackSet &packs, std::string_view id) {
    const BuiltInCatalog catalog(packs.Files());
    const GameDescriptor *g = catalog.Find(id);
    return g ? g->Name() : "";
}

struct Shelf {
    fs::path data;
    Published web;
    PackSet builtin = BuiltIn();
    explicit Shelf(const char *name) : data(Fresh(name)), web(Fresh((std::string(name) + "-web").c_str())) { web.index.revision = 6; }
    PackSet Start() const { return ChoosePacks(data, builtin); }
    // a run of the launcher: what it starts with, then its check
    GamePackNews Run(const std::string &version = "1.0.0") {
        const PackSet now = Start();
        GamePackUpdater updater(web, "https://x/library.json", data, now.Revision(), version);
        updater.Check();
        return updater.News();
    }
};

} // namespace

TEST_CASE("game library: the one built in is whole, in library.json's order") {
    const PackSet &packs = infinity::app::EmbeddedPacks();
    CHECK(packs.Revision() >= 1);
    REQUIRE(packs.Games().size() == 7);
    CHECK(packs.Games().front().id == "mkw");
    for (const GamePack &g : packs.Games()) {
        CAPTURE(g.id);
        CHECK(ValidPackId(g.id));
        for (const char *kind : {"square", "hero", "logo", "cover"}) CHECK(packs.Art(g.id, kind).starts_with("\x89PNG"));
        CHECK(g.texts.contains("en"));
    }
}

TEST_CASE("game library: an index is refused when it is not one, and its ids are folder names") {
    std::string error;
    CHECK(ParsePackIndex(R"({"format":1,"revision":3,"games":["mkw","mk8"]})", &error)->games.size() == 2);
    for (const char *bad : {"", "[]", R"({"format":2,"revision":3,"games":["mkw"]})", R"({"format":1,"games":["mkw"]})", R"({"format":1,"revision":3,"games":[]})",
                            R"({"format":1,"revision":3,"games":["../x"]})", R"({"format":1,"revision":3,"games":[{"id":"a/b"}]})",
                            R"({"format":1,"revision":3,"games":["mkw","mkw"]})"}) {
        CAPTURE(bad);
        CHECK_FALSE(ParsePackIndex(bad, &error));
    }
}

TEST_CASE("game library: a newer one is downloaded, told, and used from the next start") {
    Shelf s("packs-new");
    s.web.Add("one", Game("one", "One"));
    s.web.Add("two", Game("two", "Two"));
    CHECK(NameOf(s.Start(), "one") == "One (built in)");
    const GamePackNews news = s.Run();
    CHECK(news.ready);
    CHECK(news.games == std::vector<std::string>{"One", "Two"});

    const PackSet next = s.Start();
    CHECK(next.Revision() == 6);
    CHECK(NameOf(next, "one") == "One");
    CHECK(NameOf(next, "two") == "Two");
    CHECK(next.Art("two", "cover") == "png of Two");
    REQUIRE(next.Texts().size() == 2);
    CHECK(next.Texts()[0].code == "pt");
    CHECK_FALSE(s.Run().ready); // the same one: nothing more
    CHECK(s.web.zips == 2);

    // the next revision changes one game: only its archive comes
    s.web.index.revision = 7;
    s.web.Add("two", Game("two", "Two again"));
    CHECK(s.Run().games == std::vector<std::string>{"Two again"});
    CHECK(s.web.zips == 3);
    CHECK(NameOf(s.Start(), "one") == "One");
    CHECK(NameOf(s.Start(), "two") == "Two again");
}

TEST_CASE("game library: an older one is ignored, and a launcher with a newer one built in uses its own") {
    Shelf s("packs-old");
    s.web.Add("one", Game("one", "One"));
    s.web.index.revision = 4;
    CHECK_FALSE(s.Run().ready);
    CHECK(NameOf(s.Start(), "one") == "One (built in)");
    s.web.index.revision = 6;
    CHECK(s.Run().ready);
    CHECK(NameOf(s.Start(), "one") == "One");
    s.builtin.SetRevision(6);
    CHECK(NameOf(s.Start(), "one") == "One (built in)");
}

TEST_CASE("game library: a broken game stays as it was, the others are taken") {
    Shelf s("packs-broken");
    Files broken = Game("one", "One");
    broken["infinity.json"] = "{";
    s.web.Add("one", broken);
    s.web.Add("two", Game("two", "Two"));
    CHECK(s.Run().games == std::vector<std::string>{"Two"});
    CHECK(NameOf(s.Start(), "one") == "One (built in)");
    CHECK(NameOf(s.Start(), "two") == "Two");
    // a game that says it is another is broken too
    s.web.index.revision = 7;
    s.web.Add("two", Game("three", "Three"));
    CHECK_FALSE(s.Run().ready);
    CHECK(NameOf(s.Start(), "two") == "Two");
}

TEST_CASE("game library: a download that fails leaves everything, and is made the next time") {
    Shelf s("packs-offline");
    s.web.Add("one", Game("one", "One"));
    s.web.offline_for_zips = true;
    CHECK_FALSE(s.Run().ready);
    CHECK(NameOf(s.Start(), "one") == "One (built in)");
    CHECK_FALSE(fs::exists(NextPackFolder(s.data))); // the half made one is gone at the start
    s.web.offline_for_zips = false;
    CHECK(s.Run().ready);
    CHECK(NameOf(s.Start(), "one") == "One");
}

TEST_CASE("game library: a game for a newer launcher waits for it") {
    Shelf s("packs-min");
    s.web.Add("one", Game("one", "One"));
    s.web.Add("two", Game("two", "Two"), "2.0.0");
    CHECK(s.Run("1.0.0").games == std::vector<std::string>{"One"});
    CHECK(NameOf(s.Start(), "two").empty());
    CHECK_FALSE(s.Run("1.0.0").ready);
    CHECK(s.Run("2.0.0").games == std::vector<std::string>{"Two"}); // the same revision, the launcher updated
    CHECK(NameOf(s.Start(), "one") == "One");
    CHECK(NameOf(s.Start(), "two") == "Two");
}

TEST_CASE("game library: a folder of the developer's says what is wrong with it") {
    std::vector<std::string> errors;
    const fs::path dir = Fresh("packs-folder");
    CHECK(ReadPackFolder(dir, &errors).Games().empty());
    CHECK(errors.size() == 1);
    errors.clear();
    std::ofstream(dir / "library.json") << R"({"format":1,"revision":3,"games":["one","two"]})";
    fs::create_directories(dir / "one");
    std::ofstream(dir / "one" / "recomplauncher.json") << Manifest();
    std::ofstream(dir / "one" / "infinity.json") << Profile("one", "One");
    const PackSet packs = ReadPackFolder(dir, &errors);
    CHECK(packs.Games().size() == 1);
    REQUIRE(errors.size() == 1);
    CHECK(errors.front().starts_with("two"));
}
