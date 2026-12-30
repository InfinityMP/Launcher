#include "core/games/LiveLibrary.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <set>

#include "core/games/JsonRead.h"
#include "core/games/ManifestRules.h"
#include "core/games/RecompSupport.h"
#include "core/log/Log.h"
#include "core/mods/ModInstall.h"
#include "core/system/Archive.h"
#include "core/online/Untrusted.h"

namespace infinity::core::games {

namespace {

// What the launcher says of a game itself, whatever a manifest has there.
constexpr std::string_view kLaunchers[] = {"id", "format", "game", "recomp", "files", "texts", "min_launcher", "app", "server_game", "folder", "installed_as", "held", "fixed", "own", "guided"};

bool Blank(std::string_view text) { return text.find_first_not_of(" \t\r\n") == std::string_view::npos; }
bool Among(const auto &list, std::string_view key) { return std::find(std::begin(list), std::end(list), key) != std::end(list); }

// A game's infinity.json being put together, one top-level key at a time.
class Description {
  public:
    Description() : doc_(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free) {
        root_ = yyjson_mut_obj(doc_.get());
        yyjson_mut_doc_set_root(doc_.get(), root_);
    }
    void Put(std::string_view key, yyjson_mut_val *value) { yyjson_mut_obj_put(root_, New(key), value); }
    void Put(std::string_view key, std::string_view text) { Put(key, New(text)); }
    void Take(std::string_view key, yyjson_val *value) { Put(key, yyjson_val_mut_copy(doc_.get(), value)); }
    yyjson_mut_val *New(std::string_view text) { return yyjson_mut_strncpy(doc_.get(), text.data(), text.size()); }
    yyjson_mut_val *Object() { return yyjson_mut_obj(doc_.get()); }
    yyjson_mut_val *List() { return yyjson_mut_arr(doc_.get()); }
    yyjson_mut_val *Get(const char *key) { return yyjson_mut_obj_get(root_, key); }
    yyjson_mut_doc *Doc() { return doc_.get(); }
    std::string Text() const {
        size_t size = 0;
        char *text = yyjson_mut_write(doc_.get(), 0, &size);
        std::string out = text ? std::string(text, size) : std::string();
        free(text);
        return out;
    }

  private:
    std::unique_ptr<yyjson_mut_doc, void (*)(yyjson_mut_doc *)> doc_;
    yyjson_mut_val *root_ = nullptr;
};

std::string TextOf(yyjson_val *value) {
    size_t size = 0;
    char *text = yyjson_val_write(value, 0, &size);
    std::string out = text ? std::string(text, size) : std::string();
    free(text);
    return out;
}

bool IsAppImage(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name.ends_with(".appimage");
}

// One approved file, as a package or a mod's asset of the description. how: its system's entry of the manifest's "files".
yyjson_mut_val *Asset(Description &to, const ApprovedBuild &build, const ApprovedFile &file, yyjson_val *how) {
    yyjson_mut_val *a = to.Object();
    const auto put = [&](const char *key, std::string_view text) { yyjson_mut_obj_put(a, to.New(key), to.New(text)); };
    put("repo", build.repo), put("tag", build.tag), put("name", file.name), put("sha256", file.sha256);
    yyjson_mut_obj_put(a, to.New("size"), yyjson_mut_uint(to.Doc(), file.size));
    put("kind", IsAppImage(file.name) ? "appimage" : "zip");
    put("strip", json::Str(how, "strip"));
    yyjson_mut_obj_put(a, to.New("avx2"), yyjson_mut_bool(to.Doc(), json::Bool(how, "avx2")));
    return a;
}

const FirstApp *FirstOf(const FirstApps &first, std::string_view app) {
    const auto it = std::find_if(first.begin(), first.end(), [&](const FirstApp &f) { return f.app == app; });
    return it == first.end() ? nullptr : &*it;
}

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// The name each app's game has in the library: from before where it is one of those, else of its number. An app without a number is
// a game by itself.
class GameNames {
  public:
    GameNames(const std::vector<DescribedApp> &apps, const GameApps &mine, const FirstApps &first) : first_(first) {
        for (const FirstApp &f : first)
            if (f.steamgriddb) by_number_.emplace(f.steamgriddb, f.game);
        // a number that was put right: the player's games go on under the name they have
        for (const DescribedApp &a : apps)
            if (const FirstApp *f = FirstOf(first, a.build.app); f && a.build.steamgriddb && !by_number_.contains(a.build.steamgriddb)) by_number_.emplace(a.build.steamgriddb, f->game);
        std::set<std::string> taken;
        for (const DescribedApp &a : apps) taken.insert(Of(a.build));
        for (const auto &[game, app] : mine)
            for (const DescribedApp &a : apps)
                if (a.build.app == app && !taken.contains(game) && a.build.steamgriddb && !by_number_.contains(a.build.steamgriddb)) by_number_.emplace(a.build.steamgriddb, game);
    }
    std::string Of(const ApprovedBuild &build) const {
        if (const auto it = by_number_.find(build.steamgriddb); build.steamgriddb && it != by_number_.end()) return it->second;
        if (build.steamgriddb) return "sgdb-" + std::to_string(build.steamgriddb);
        if (const FirstApp *f = FirstOf(first_, build.app)) return std::string(f->game);
        return "app-" + build.app;
    }

  private:
    const FirstApps &first_;
    std::map<uint64_t, std::string> by_number_;
};

// Where a new install of the app's recomp goes: a folder of its own, but for the games that had one before.
std::string FolderOf(const std::string &app, const FirstApps &first) {
    if (const FirstApp *f = FirstOf(first, app)) return std::string(f->game);
    const bool taken = std::any_of(first.begin(), first.end(), [&](const FirstApp &f) { return f.game == app; });
    return taken ? app + "-app" : app;
}

std::string FolderTaken(const std::string &folder) { return "the folder \"" + folder + "\" is another mod's of this recomp: \"id\" in \"mod\" is each mod's own"; }

struct Composed {
    std::string recomplauncher_json, infinity_json;
    std::string mod;    // the online mod's name ("" it is built in)
    std::string folder; // and its folder
    std::string repo;   // the recomp's
    std::string name;   // and its name
    std::string source; // the repository its files come from
    std::string recomp; // ModOption::recomp
    std::vector<Platform> systems; // ModOption::systems
};

// The game as that version of an app describes it, or nothing, with why. game: its name in the library. firsts: what this launcher
// does for the apps from before the games came as apps.
std::optional<Composed> Compose(const ApprovedBuild &build, const std::string &manifest, const std::string &game, const FirstApps &firsts, std::string *why) {
    const FirstApp *first = FirstOf(firsts, build.app);
    const auto no = [&](std::string said) {
        if (why) *why = std::move(said);
        return std::nullopt;
    };
    const json::Doc from(manifest);
    yyjson_val *m = from.Root(), *its_mod = json::Get(m, "mod"), *recomp = json::Get(m, "recomp"), *files = json::Get(m, "files");
    const bool is_mod = yyjson_is_obj(its_mod);
    if (!yyjson_is_obj(recomp)) return no("it has no \"recomp\": an app describes its game whole, for a mod too");
    if (const std::string adapter = json::Str(m, "launch_adapter"); !adapter.empty() && !(first && first->adapter == adapter))
        return no("\"launch_adapter\" is for games the launcher has a part of its own for");
    Description to;
    size_t i, n;
    yyjson_val *key, *value;
    yyjson_obj_foreach(m, i, n, key, value)
        if (const std::string name = json::Str(key); !Among(kLaunchers, name) && !yyjson_is_null(value)) to.Take(name, value);
    to.Put("id", game), to.Put("server_game", build.app), to.Put("folder", FolderOf(build.app, firsts));
    to.Put("fixed", yyjson_mut_bool(to.Doc(), true)); // the recomp is the one that was approved with it, until the next version

    Composed out;
    if (is_mod) {
        const ApprovedFile *file = nullptr;
        for (const ApprovedFile &f : build.files)
            if (!file && ParsePlatform(f.system) && mods::HasFormat(f.name, system::ReadableArchiveFormats())) file = &f;
        if (!file) return no("a mod comes as an archive");
        yyjson_mut_val *mod = to.Get("mod");
        const auto put = [&](const char *k, yyjson_mut_val *v) { yyjson_mut_obj_put(mod, to.New(k), v); };
        put("app", to.New(build.app)), put("version", to.New(build.version)), put("asset", Asset(to, build, *file, nullptr));
        // the mod its players have from before it came this way
        out.mod = json::Str(its_mod, "name"), out.folder = json::Str(its_mod, "id");
        const bool from_before = first && !first->mod.empty() && first->mod == out.folder;
        put("adopts", yyjson_mut_bool(to.Doc(), from_before));
        // the player's account is for those: any other mod signs in with the SDK, and is told the name
        if (yyjson_mut_val *online = yyjson_mut_obj_get(mod, "online"); !from_before && yyjson_mut_is_obj(online))
            for (const char *account : {"secret_key", "store_key", "consent_key", "discord_key"}) yyjson_mut_obj_put(online, to.New(account), to.New(""));
    } else {
        to.Put("app", build.app);
        if (build.HasFiles()) {
            yyjson_mut_val *packages = to.Object();
            for (const ApprovedFile &f : build.files) {
                if (!ParsePlatform(f.system) || !(IsAppImage(f.name) || mods::HasFormat(f.name, system::ReadableArchiveFormats()))) continue;
                yyjson_mut_val *list = to.List();
                yyjson_mut_arr_append(list, Asset(to, build, f, json::Get(files, f.system.c_str())));
                yyjson_mut_obj_put(packages, to.New(f.system), list);
            }
            if (yyjson_mut_obj_size(packages) == 0) return no("none of its files is one the launcher unpacks");
            to.Put("repo", build.repo), to.Put("version", build.version), to.Put("packages", packages);
        } else if (!yyjson_is_obj(json::Get(m, "packages"))) {
            return no("the release has no file for Windows or Linux, so its \"packages\" have to name those of the recomp");
        }
    }
    // what the recomp's own file says it is of, as an install of it will
    if (const std::string of = json::Str(recomp, "repo"); !of.empty()) {
        yyjson_mut_val *accepted = to.Get("accepted_repos");
        if (!yyjson_mut_is_arr(accepted)) to.Put("accepted_repos", accepted = to.List());
        yyjson_mut_arr_append(accepted, to.New(of));
    }
    out.recomplauncher_json = TextOf(recomp);

    // read as a game library's own files are
    std::string error;
    const auto profile = ParseInfinityProfile(to.Text(), &error);
    if (!profile && is_mod) return no("it describes the game too, which needs \"name\", \"repo\", \"version\" and \"packages\" (" + error + ")");
    if (!profile) return no(error.empty() ? "it does not describe a game" : error);
    const auto start = ParseRecompManifest(out.recomplauncher_json, &error);
    if (!start) return no("\"recomp\": " + error);
    if (profile->PackageFor(Platform::WindowsX64) == nullptr && profile->PackageFor(Platform::LinuxX64) == nullptr) return no("no \"packages\" for Windows or Linux");
    if (Blank(profile->version)) return no("no \"version\": the recomp's, whose files \"packages\" names");
    for (const Platform system : {Platform::WindowsX64, Platform::LinuxX64, Platform::LinuxArm64}) {
        const bool mod = !is_mod || std::any_of(build.files.begin(), build.files.end(), [&](const ApprovedFile &f) {
            return f.system == PlatformName(system) && mods::HasFormat(f.name, system::ReadableArchiveFormats());
        });
        if (const Package *package = profile->PackageFor(system); mod && package && !package->assets.empty()) out.systems.push_back(system);
    }
    for (const Platform system : {Platform::LinuxX64, Platform::WindowsX64})
        if (const Package *package = profile->PackageFor(system); package && !package->assets.empty()) out.source = package->assets.front().repo;
    out.name = online::CleanText(json::Str(recomp, "name"), 60);
    out.repo = RecompRepo(*profile);
    out.recomp = is_mod ? Lower(out.repo) : "app:" + build.app;
    to.Put("installed_as", out.recomp), out.infinity_json = to.Text();
    return out;
}

} // namespace

LiveLibrary MergeLive(const PackSet &library, const std::vector<DescribedApp> &apps, const GameApps &mine, const FirstApps &first, const std::vector<LibraryEntry> &entries) {
    LiveLibrary out;
    std::set<std::string> aside;
    for (const LibraryEntry &e : entries)
        if (!e.aside.empty()) aside.insert(e.aside);
    out.packs.SetRevision(library.Revision());
    for (const GamePack &pack : library.Games()) out.packs.Add(pack);
    const auto leave_out = [&](const DescribedApp &a, const std::string &why) {
        log::Info("game library: {} {} left out: {}", a.build.app, a.build.version, why);
        out.left_out.emplace_back(a.build.app, why);
    };

    struct Candidate {
        const DescribedApp *app;
        Composed composed;
    };
    const GameNames names(apps, mine, first);
    std::vector<std::pair<std::string, std::vector<Candidate>>> games; // as the list has them
    for (const DescribedApp &a : apps) {
        const std::string game = names.Of(a.build);
        const auto in_use = mine.find(game);
        if (!a.listed && !aside.contains(a.build.app) && (in_use == mine.end() || in_use->second != a.build.app)) continue;
        std::string why;
        if (library.Find(game)) why = "the game library in the folder has the game \"" + game + "\"";
        auto composed = why.empty() ? Compose(a.build, a.manifest, game, first, &why) : std::nullopt;
        if (!composed) {
            leave_out(a, why);
            continue;
        }
        auto it = std::find_if(games.begin(), games.end(), [&](const auto &g) { return g.first == game; });
        if (it == games.end()) it = games.insert(games.end(), {game, {}});
        it->second.push_back({&a, std::move(*composed)});
    }

    for (auto &[game, found] : games) {
        // the one the player has, else the first on the list
        const auto wanted = mine.find(game);
        size_t use = found.size();
        for (size_t i = 0; i < found.size(); ++i)
            if (wanted != mine.end() && found[i].app->build.app == wanted->second) use = i;
        if (use == found.size()) {
            // a player's game from before waits for the app it was played with, and so does one with another recomp installed: no other
            // app comes over it
            const FirstApp *f = wanted == mine.end() ? nullptr : FirstOf(first, wanted->second);
            const auto has = std::find_if(entries.begin(), entries.end(), [&](const LibraryEntry &e) { return e.game_id == game && e.aside.empty() && !e.gone; });
            const auto fits = [&](const Candidate &c) { return has == entries.end() || (has->recomp.empty() ? wanted == mine.end() : c.composed.recomp == has->recomp); };
            const auto it = std::find_if(found.begin(), found.end(), fits);
            if ((f && f->game == game) || it == found.end()) {
                log::Info("game library: {} is played with {}, which is not here now", game, wanted == mine.end() ? "an app" : wanted->second);
                continue;
            }
            use = static_cast<size_t>(it - found.begin());
        }
        for (size_t i = found.size(); i-- > 0;) {
            const Composed &c = found[i].composed;
            if (i == use || c.folder.empty()) continue;
            // two mods in one folder of one install would be one with the files of both: the one the player has stays, else the first
            const auto same = [&](size_t j) { return c.folder == found[j].composed.folder && c.recomp == found[j].composed.recomp; };
            bool taken = same(use);
            for (size_t j = 0; j < i; ++j) taken = taken || same(j);
            if (!taken) continue;
            leave_out(*found[i].app, FolderTaken(c.folder));
            found.erase(found.begin() + static_cast<std::ptrdiff_t>(i));
            if (i < use) --use;
        }
        auto &options = out.options[game];
        for (size_t i = 0; i < found.size(); ++i) {
            const ApprovedBuild &b = found[i].app->build;
            Composed &c = found[i].composed;
            const bool is_mod = !c.mod.empty(), elsewhere = !is_mod && !b.HasFiles() && !c.name.empty(); // a recomp that somebody else releases
            const auto owner = [](const std::string &repo) { return repo.substr(0, repo.find('/')); };
            const std::string recomp_author = owner(c.source);
            options.push_back({b.app, is_mod ? c.mod : elsewhere ? c.name : b.name, is_mod ? owner(b.repo) : recomp_author, i == use, c.repo, c.recomp,
                               {out.packs.Keep(std::move(c.recomplauncher_json)), out.packs.Keep(std::move(c.infinity_json))}, b.Whose(), b.trusted, is_mod ? c.name : std::string(), is_mod ? recomp_author : std::string(), std::move(c.systems)});
        }
        GamePack now;
        now.id = game, now.files = options[use].files;
        out.packs.Add(std::move(now));
        const ApprovedBuild &build = found[use].app->build;
        if (build.steamgriddb) out.steamgriddb.emplace(game, build.steamgriddb);
        out.described_by.emplace(game, build.app);
    }
    return out;
}

GameApps PlayedWith(GameApps apps, const std::vector<LibraryEntry> &entries, const FirstApps &first) {
    for (const LibraryEntry &e : entries) {
        const auto it = std::find_if(first.begin(), first.end(), [&](const FirstApp &f) { return f.game == e.game_id; });
        if (e.gone || !e.aside.empty() || it == first.end()) continue;
        if (std::string &app = apps[e.game_id]; app.empty()) app = it->app;
    }
    return apps;
}

bool ReadableManifest(const ApprovedBuild &build, const std::string &manifest, std::string_view launcher_version, std::string *why) {
    const auto no = [&](const std::string &said) {
        if (why) *why = said;
        return false;
    };
    const json::Doc doc(manifest);
    yyjson_val *m = doc.Root();
    if (!yyjson_is_obj(m)) return no("it is not a JSON object");
    if (const std::string oldest = json::Str(m, "min_launcher"); !oldest.empty() && update::CompareVersions(launcher_version.substr(0, launcher_version.find('-')), oldest) < 0) // a candidate of 0.2.0 reads what 0.2.0 does
        return no("it needs launcher " + oldest);
    if (json::U64(m, "format") != 1) return no("a \"format\" this launcher does not know");
    if (const std::string wrong = BrokenRule(m); !wrong.empty()) return no(wrong);
    return Compose(build, manifest, "game", AppsFromBefore(), why).has_value();
}

bool JoinsLibrary(const DescribedApp &app, const std::vector<DescribedApp> &others, const PackSet &library, std::string *why, const FirstApps &first) {
    const auto no = [&](const std::string &said) {
        if (why) *why = said;
        return false;
    };
    if (const std::string game = GameNames(others, {}, first).Of(app.build); library.Find(game)) return no("the game library in the folder has the game \"" + game + "\"");
    const auto its = Compose(app.build, app.manifest, "game", first, why);
    if (!its) return false;
    if (its->folder.empty()) return true;
    for (const DescribedApp &o : others) { // those before it on the list
        if (o.build.app == app.build.app) break;
        const auto other = o.listed ? Compose(o.build, o.manifest, "game", first, nullptr) : std::nullopt;
        if (other && other->folder == its->folder && other->recomp == its->recomp) return no(FolderTaken(its->folder));
    }
    return true;
}

std::string CheckManifest(const std::string &manifest, const std::vector<DescribedApp> &others, const PackSet &library, std::string_view launcher_version, const std::string &app_id, std::string *said) {
    // as it would come: a version of an app, with a file for each system
    DescribedApp app;
    app.listed = true, app.manifest = manifest;
    ApprovedBuild &b = app.build;
    b.app = app_id.empty() ? "yourapp" : app_id, b.name = "your app", b.version = "1.0.0", b.tag = "v1.0.0", b.repo = "you/yourapp";
    if (manifest.size() > kMaxManifest) return "it is larger than 128 KB";
    if (manifest.starts_with("\xEF\xBB\xBF")) return "it begins with a byte order mark: save it as UTF-8 without one";
    yyjson_read_err wrong{};
    std::string text = manifest;
    if (yyjson_doc *read = yyjson_read_opts(text.data(), text.size(), 0, nullptr, &wrong)) yyjson_doc_free(read);
    else return "it is not JSON: " + std::string(wrong.msg ? wrong.msg : "") + ", line " + std::to_string(1 + std::count(manifest.begin(), manifest.begin() + static_cast<std::ptrdiff_t>(std::min(wrong.pos, manifest.size())), '\n'));
    const json::Doc doc(manifest);
    const std::string adapter = json::Str(doc.Root(), "launch_adapter");
    const bool is_mod = yyjson_is_obj(json::Get(doc.Root(), "mod"));
    std::string only; // what the launcher has a part of its own for goes to the app it is of
    if (app_id.empty())
        for (const FirstApp &f : AppsFromBefore())
            if (!adapter.empty() && f.adapter == adapter) only = f.app;
    if (!only.empty()) b.app = only;
    // a whole recomp that names its files comes in a release without any
    b.files.push_back({"manifest", "infinity.json", manifest.size(), std::string(64, 'c')});
    if (is_mod || !json::Get(doc.Root(), "packages"))
        for (const char *system : {"windows-x64", "linux-x64"})
            b.files.push_back({system, std::string("yourapp-1.0.0-") + system + ".zip", 1, std::string(64, 'a')});
    std::string why;
    if (!ReadableManifest(b, manifest, launcher_version, &why) || !JoinsLibrary(app, others, library, &why)) return why;
    if (said) {
        const std::string name = json::Str(doc.Root(), "name");
        *said = is_mod ? json::Str(json::Get(doc.Root(), "mod"), "name") + ", a mod for " + name : name + ", with its multiplayer built in";
        if (!only.empty()) *said += ". Its \"launch_adapter\" is for the app \"" + only + "\" alone";
    }
    return {};
}

} // namespace infinity::core::games
