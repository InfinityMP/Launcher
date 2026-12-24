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

namespace infinity::core::games {

namespace {

// What the launcher says of a game itself, whatever a manifest has there.
constexpr std::string_view kLaunchers[] = {"id", "format", "game", "recomp", "files", "min_launcher", "app", "server_game", "held",
                                           "channel", "known_repos", "accepted_repos", "fixed"}; // whose recomp it is, and what updates by itself
// Which build of the recomp it is.
constexpr std::string_view kPinned[] = {"repo", "version", "packages"};
// What belongs to the online mod, not to the recomp: all that another author's mod changes in a game of the library.
constexpr std::string_view kOnline[] = {"mod", "online_options", "rooms", "sdk", "track_records", "mastery", "soon_tabs"};

bool Among(const auto &list, std::string_view key) { return std::find(std::begin(list), std::end(list), key) != std::end(list); }

// A game's infinity.json being put together, one top-level key at a time.
class Description {
  public:
    explicit Description(yyjson_val *from = nullptr) : doc_(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free) {
        root_ = from ? yyjson_val_mut_copy(doc_.get(), from) : yyjson_mut_obj(doc_.get());
        yyjson_mut_doc_set_root(doc_.get(), root_);
    }
    void Put(std::string_view key, yyjson_mut_val *value) { yyjson_mut_obj_put(root_, New(key), value); }
    void Put(std::string_view key, std::string_view text) { Put(key, New(text)); }
    // A key of a manifest; null takes the library's away.
    void Take(std::string_view key, yyjson_val *value) {
        if (yyjson_is_null(value)) Remove(key);
        else Put(key, yyjson_val_mut_copy(doc_.get(), value));
    }
    void Remove(std::string_view key) { yyjson_mut_obj_remove_key(root_, std::string(key).c_str()); }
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

// The app of the mod, or of the whole recomp, that the game library describes the game with.
std::string LibraryApp(const InfinityProfile &p) { return p.mod && !p.mod->app.empty() ? p.mod->app : p.server_game; }

std::optional<InfinityProfile> ProfileOf(const GamePack &pack) {
    std::string error;
    return ParseInfinityProfile(pack.files.infinity_json, &error);
}

bool Playable(const InfinityProfile &p) { return !p.held && p.stage != GameStage::Soon; }

struct Composed {
    std::string recomplauncher_json, infinity_json;
    std::string mod;  // the online mod's name ("" it is built in)
    std::string folder; // and its folder
    std::string repo; // the recomp's
};

// The game as that version of an app has it, or nothing, with why. base: what the library says of it (null: it does not have
// the game, or nobody can play it yet). own: the app is the one the library has the game with.
std::optional<Composed> Compose(const GamePack *base, const ApprovedBuild &build, const std::string &manifest, bool own, std::string *why) {
    const auto no = [&](std::string said) {
        if (why) *why = std::move(said);
        return std::nullopt;
    };
    const json::Doc from(manifest);
    yyjson_val *m = from.Root(), *its_mod = json::Get(m, "mod"), *recomp = json::Get(m, "recomp"), *files = json::Get(m, "files");
    const std::string game = json::Str(m, "game");
    const bool is_mod = yyjson_is_obj(its_mod), whole = yyjson_is_obj(recomp);
    if (!is_mod && !whole) return no("it has neither \"mod\" nor \"recomp\"");
    if (!base && !whole) return no("the launcher does not know the game \"" + game + "\", so it needs the whole description, with \"recomp\"");
    if (base && !own && !is_mod) return no("the launcher has the game \"" + game + "\" from somebody else");

    const json::Doc library(base ? base->files.infinity_json : std::string_view("{}"));
    const auto had = base ? ProfileOf(*base) : std::nullopt;
    if (const std::string adapter = json::Str(m, "launch_adapter"); !adapter.empty() && !(own && had && had->launch_adapter == adapter))
        return no("\"launch_adapter\" is for games the launcher has a part of its own for");
    Description to(library.Root());
    if (base && !own) {
        for (const std::string_view key : kOnline) to.Remove(key);
        to.Remove("launch_adapter"), to.Remove("server_file"); // they take the player online with the library's own
    }
    size_t i, n;
    yyjson_val *key, *value;
    // the library's recomp moves on with it: a description written before that does not take it back
    const bool older = base && is_mod && had && update::CompareVersions(json::Str(m, "version"), had->version) < 0;
    const bool names_recomp = !base || (own && !older && (json::Get(m, "packages") || json::Get(m, "repo")));
    yyjson_obj_foreach(m, i, n, key, value) {
        const std::string name = json::Str(key);
        if (Among(kLaunchers, name) || (base && !own && !Among(kOnline, name)) || (older && Among(kPinned, name))) continue;
        to.Take(name, value);
    }
    to.Put("id", game), to.Put("server_game", build.app);
    to.Remove("app"), to.Remove("held");
    if (names_recomp) to.Put("fixed", yyjson_mut_bool(to.Doc(), true));

    Composed out;
    if (is_mod) {
        const ApprovedFile *file = nullptr;
        for (const ApprovedFile &f : build.files)
            if (!file && ParsePlatform(f.system) && mods::HasFormat(f.name, system::ReadableArchiveFormats())) file = &f;
        if (!file) return no("a mod comes as an archive");
        yyjson_mut_val *mod = to.Get("mod");
        const auto put = [&](const char *k, yyjson_mut_val *v) { yyjson_mut_obj_put(mod, to.New(k), v); };
        put("app", to.New(build.app)), put("version", to.New(build.version)), put("asset", Asset(to, build, *file, nullptr));
        // the library's own mod, which its players have from before it came this way
        const bool was = own && had && had->mod && OwnMod(*had->mod) && had->mod->id == json::Str(its_mod, "id");
        put("adopts", yyjson_mut_bool(to.Doc(), was));
        // the player's account is for the network's own mods: another author's signs in with the SDK, and is told the name
        if (yyjson_mut_val *online = yyjson_mut_obj_get(mod, "online"); !own && yyjson_mut_is_obj(online))
            for (const char *account : {"secret_key", "store_key", "consent_key", "discord_key"}) yyjson_mut_obj_put(online, to.New(account), to.New(""));
        // where a game's mods go is the recomp's to say
        if (base && !own && had && had->mod) put("mods_dir", to.New(had->mod->mods_dir));
        out.mod = json::Str(its_mod, "name"), out.folder = json::Str(its_mod, "id");
    } else {
        if (own) to.Remove("mod");
        yyjson_mut_val *packages = to.Object();
        for (const ApprovedFile &f : build.files) {
            if (!ParsePlatform(f.system) || !(IsAppImage(f.name) || mods::HasFormat(f.name, system::ReadableArchiveFormats()))) continue;
            yyjson_mut_val *list = to.List();
            yyjson_mut_arr_append(list, Asset(to, build, f, json::Get(files, f.system.c_str())));
            yyjson_mut_obj_put(packages, to.New(f.system), list);
        }
        if (yyjson_mut_obj_size(packages) == 0) return no("none of its files is one the launcher unpacks");
        to.Put("app", build.app), to.Put("repo", build.repo), to.Put("version", build.version), to.Put("packages", packages);
    }
    out.recomplauncher_json = whole && (own || !base) ? TextOf(recomp) : std::string(base->files.recomplauncher_json);
    if (whole && (own || !base)) // what the recomp's own file says it is of, as an install of it will
        if (const std::string of = json::Str(recomp, "repo"); !of.empty()) {
            yyjson_mut_val *accepted = to.Get("accepted_repos");
            if (!yyjson_mut_is_arr(accepted)) to.Put("accepted_repos", accepted = to.List());
            yyjson_mut_arr_append(accepted, to.New(of));
        }
    out.infinity_json = to.Text();

    // read as the library's own files are
    std::string error;
    const auto profile = ParseInfinityProfile(out.infinity_json, &error);
    if (!profile && !base && is_mod) return no("with \"recomp\" it describes the game too, which needs \"name\", \"repo\", \"version\" and \"packages\" (" + error + ")");
    if (!profile) return no(error.empty() ? "it does not describe a game" : error);
    const auto start = ParseRecompManifest(out.recomplauncher_json, &error);
    if (!start) return no("\"recomp\": " + error);
    if (!base && profile->PackageFor(Platform::WindowsX64) == nullptr && profile->PackageFor(Platform::LinuxX64) == nullptr)
        return no("no \"packages\" for Windows or Linux");
    out.repo = RecompRepo(*profile);
    return out;
}

// The library's own description of a game whose app was taken back, with nothing newer known of it: its files are those of the
// list all the same, which has none.
Composed UnderTheList(const GamePack &pack, const InfinityProfile &profile, const std::string &app) {
    const json::Doc library(pack.files.infinity_json);
    Description to(library.Root());
    if (profile.mod) {
        yyjson_mut_val *mod = to.Get("mod");
        yyjson_mut_obj_put(mod, to.New("app"), to.New(app));
        yyjson_mut_obj_put(mod, to.New("adopts"), yyjson_mut_bool(to.Doc(), OwnMod(*profile.mod)));
    } else {
        to.Put("app", app);
    }
    return {std::string(pack.files.recomplauncher_json), to.Text(), profile.mod ? profile.mod->name : std::string(),
            profile.mod ? profile.mod->id : std::string(), RecompRepo(profile)};
}

// The library's description of a game that can be played, or none: what a whole description from an app replaces.
const GamePack *BaseOf(const GamePack *pack, const std::optional<InfinityProfile> &profile) {
    return pack && profile && Playable(*profile) ? pack : nullptr;
}

} // namespace

LiveLibrary MergeLive(const PackSet &library, const std::vector<DescribedApp> &apps, const GameApps &mine) {
    LiveLibrary out;
    out.packs.SetRevision(library.Revision());
    std::vector<std::pair<std::string, std::vector<const DescribedApp *>>> by_game; // as the list has them
    std::set<std::string, std::less<>> taken_back; // the apps nothing else is known of
    for (const DescribedApp &a : apps) {
        if (a.manifest.empty()) {
            taken_back.insert(a.build.app);
            continue;
        }
        const json::Doc doc(a.manifest);
        const std::string game = json::Str(doc.Root(), "game");
        const auto in_use = mine.find(game);
        if (!a.listed && (in_use == mine.end() || in_use->second != a.build.app)) {
            if (a.taken_back) taken_back.insert(a.build.app);
            continue;
        }
        auto it = std::find_if(by_game.begin(), by_game.end(), [&](const auto &g) { return g.first == game; });
        if (it == by_game.end()) it = by_game.insert(by_game.end(), {game, {}});
        it->second.push_back(&a);
    }
    const auto taken_folder = [](const Composed &c) { return "the folder \"" + c.folder + "\" is another mod's of this game: \"id\" in \"mod\" is each mod's own"; };
    const auto leave_out = [&](const DescribedApp &a, const std::string &why) {
        log::Info("game library: {} {} left out: {}", a.build.app, a.build.version, why);
        out.left_out.emplace_back(a.build.app, why);
    };

    struct Candidate {
        const DescribedApp *app = nullptr; // null: the library's own
        Composed composed;
    };
    // The game with the one of its mods the player has, or the first; null pack: the library does not have it.
    const auto add = [&](const std::string &game, const GamePack *pack, const std::vector<const DescribedApp *> &offered) {
        const auto profile = pack ? ProfileOf(*pack) : std::nullopt;
        const GamePack *base = BaseOf(pack, profile);
        const std::string own = profile ? LibraryApp(*profile) : std::string();
        std::vector<Candidate> found;
        if (base) found.emplace_back().composed.folder = profile->mod ? profile->mod->id : std::string();
        for (const DescribedApp *a : offered) {
            const bool is_own = pack && a->build.app == own;
            std::string why;
            if (pack && !base && !is_own) { // coming soon: its place is kept for who the library says it is of
                leave_out(*a, "the launcher keeps the game \"" + game + "\" for another app");
                continue;
            }
            auto composed = Compose(base, a->build, a->manifest, is_own, &why);
            if (!composed) leave_out(*a, why);
            else if (!is_own && base && !composed->folder.empty() && composed->folder == found.front().composed.folder) leave_out(*a, taken_folder(*composed));
            else if (is_own && base) found.front() = {a, std::move(*composed)};
            else found.push_back({a, std::move(*composed)});
        }
        if (found.empty()) {
            if (pack) out.packs.Add(*pack);
            return;
        }
        if (base && !found.front().app && taken_back.contains(own)) found.front().composed = UnderTheList(*base, *profile, own);
        const auto wanted = mine.find(game);
        size_t use = 0;
        for (size_t i = 0; i < found.size(); ++i) {
            const std::string app = found[i].app ? found[i].app->build.app : own;
            if (wanted != mine.end() && !wanted->second.empty() && app == wanted->second) use = i;
        }
        for (size_t i = found.size(); i-- > 0;) {
            if (i == use) continue;
            // a game of its own by that name, from elsewhere, is not a mod of this one
            const bool another = !base && !SameRepo(found[i].composed.repo, found[use].composed.repo);
            // two mods in one folder would be one with the files of both: the one the player has stays, else the first
            const auto same = [&](size_t j) { return !found[i].composed.folder.empty() && found[i].composed.folder == found[j].composed.folder; };
            bool taken = same(use);
            for (size_t j = 0; j < i; ++j) taken = taken || same(j);
            if (!another && !taken) continue;
            if (found[i].app)
                leave_out(*found[i].app, another ? "the game \"" + game + "\" is another one here, of " + found[use].composed.repo
                                                 : taken_folder(found[i].composed));
            found.erase(found.begin() + static_cast<std::ptrdiff_t>(i));
            if (i < use) --use;
        }
        GamePack now = pack ? *pack : GamePack{};
        now.id = game;
        Candidate &used = found[use];
        if (!used.composed.infinity_json.empty())
            now.files = {out.packs.Keep(std::move(used.composed.recomplauncher_json)), out.packs.Keep(std::move(used.composed.infinity_json))};
        if (used.app && used.app->build.steamgriddb) out.steamgriddb[game] = used.app->build.steamgriddb;
        out.packs.Add(std::move(now));
        if (offered.empty()) return;
        auto &options = out.options[game];
        for (size_t i = 0; i < found.size(); ++i) {
            const Candidate &c = found[i];
            ModOption o;
            if (c.app) o.app = c.app->build.app, o.name = c.composed.mod.empty() ? c.app->build.name : c.composed.mod, o.authors = c.app->build.authors;
            else o.name = profile->mod ? profile->mod->name : profile->name;
            o.in_use = i == use;
            options.push_back(std::move(o));
        }
    };

    for (const GamePack &pack : library.Games()) {
        const auto it = std::find_if(by_game.begin(), by_game.end(), [&](const auto &g) { return g.first == pack.id; });
        add(pack.id, &pack, it == by_game.end() ? std::vector<const DescribedApp *>() : it->second);
    }
    for (const auto &[game, offered] : by_game)
        if (!library.Find(game)) add(game, nullptr, offered);
    return out;
}

bool ReadableManifest(const ApprovedBuild &build, const std::string &manifest, std::string_view launcher_version, std::string *why) {
    const auto no = [&](const std::string &said) {
        if (why) *why = said;
        return false;
    };
    const json::Doc doc(manifest);
    yyjson_val *m = doc.Root();
    if (!yyjson_is_obj(m)) return no("it is not a JSON object");
    if (const std::string oldest = json::Str(m, "min_launcher"); !oldest.empty() && update::CompareVersions(std::string(launcher_version), oldest) < 0)
        return no("it needs launcher " + oldest);
    if (json::U64(m, "format") != 1) return no("a \"format\" this launcher does not know");
    if (const std::string wrong = BrokenRule(m); !wrong.empty()) return no(wrong);
    // a mod that says no more than its game leaves the rest to the library: over any game, it has to read
    const bool whole = yyjson_is_obj(json::Get(m, "recomp"));
    GamePack any;
    any.files = {R"({"format":1,"start":{"program":"x"}})", R"({"id":"x","name":"x","repo":"x/x"})"};
    const std::string adapter = json::Str(m, "launch_adapter"); // whose it may be, only the library says
    if (!adapter.empty()) {
        Description without(m);
        without.Remove("launch_adapter");
        return ReadableManifest(build, without.Text(), launcher_version, why);
    }
    return Compose(whole ? nullptr : &any, build, manifest, false, why).has_value();
}

bool JoinsLibrary(const DescribedApp &app, const PackSet &library, std::string *why) {
    DescribedApp alone = app;
    alone.listed = true;
    const json::Doc doc(app.manifest);
    const LiveLibrary live = MergeLive(library, {alone}, {{json::Str(doc.Root(), "game"), app.build.app}});
    if (live.left_out.empty()) return true;
    if (why) *why = live.left_out.front().second;
    return false;
}

std::string CheckManifest(const std::string &manifest, const PackSet &library, std::string_view launcher_version, const std::string &app_id, std::string *said) {
    // as it would come: a version of an app, with a file for each system
    DescribedApp app;
    app.listed = true, app.manifest = manifest;
    ApprovedBuild &b = app.build;
    b.app = app_id.empty() ? "yourapp" : app_id, b.name = "your app", b.version = "1.0.0", b.tag = "v1.0.0", b.repo = "you/yourapp";
    for (const char *system : {"windows-x64", "linux-x64"})
        b.files.push_back({system, std::string("yourapp-1.0.0-") + system + ".zip", 1, std::string(64, 'a')});
    if (manifest.size() > kMaxManifest) return "it is larger than 128 KB";
    if (manifest.starts_with("\xEF\xBB\xBF")) return "it begins with a byte order mark: save it as UTF-8 without one";
    yyjson_read_err wrong{};
    std::string text = manifest;
    if (yyjson_doc *read = yyjson_read_opts(text.data(), text.size(), 0, nullptr, &wrong)) yyjson_doc_free(read);
    else return "it is not JSON: " + std::string(wrong.msg ? wrong.msg : "") + ", line " + std::to_string(1 + std::count(manifest.begin(), manifest.begin() + static_cast<std::ptrdiff_t>(std::min(wrong.pos, manifest.size())), '\n'));
    const json::Doc doc(manifest);
    const std::string game = json::Str(doc.Root(), "game");
    const bool whole = yyjson_is_obj(json::Get(doc.Root(), "recomp")), is_mod = yyjson_is_obj(json::Get(doc.Root(), "mod"));
    const GamePack *pack = library.Find(game);
    std::string why, only; // only: a game the library has goes to the app it has it from, and to no other
    if (!ReadableManifest(b, manifest, launcher_version, &why)) return why;
    if (const auto profile = pack ? ProfileOf(*pack) : std::nullopt; app_id.empty() && whole && profile && (!is_mod || !Playable(*profile))) only = LibraryApp(*profile);
    if (!only.empty()) b.app = only;
    if (!JoinsLibrary(app, library, &why)) return why;
    const LiveLibrary live = MergeLive(library, {app}, {{game, b.app}});
    if (said) {
        const BuiltInCatalog read({live.packs.Find(game)->files});
        const std::string name = read.All().empty() ? game : read.All().front().Name();
        *said = is_mod ? json::Str(json::Get(doc.Root(), "mod"), "name") + ", a mod for " + name : name + ", with its multiplayer built in";
        *said += pack ? " (the launcher has this game)" : " (a new game for the launcher)";
        if (!only.empty()) *said += ". From the app \"" + only + "\" alone: any other needs a \"game\" of its own, or a \"mod\"";
    }
    return {};
}

} // namespace infinity::core::games
