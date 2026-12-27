#include "core/games/ApprovedMods.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <system_error>

#include "core/config/DataLocation.h"
#include "core/games/JsonRead.h"
#include "core/games/LiveLibrary.h"
#include "core/games/ManifestRules.h"
#include "core/log/Log.h"
#include "core/mods/ModInstall.h"
#include "core/online/Endpoints.h"
#include "core/online/Untrusted.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "core/system/HttpStream.h"
#include "core/system/Sha256.h"

extern "C" {
#include "updater/upd_crypto.h"
}

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr size_t kMaxBytes = 4 * 1024 * 1024;               // the list's own limit
constexpr uint64_t kMaxFile = 4ull * 1024 * 1024 * 1024;    // and a file's
constexpr std::chrono::seconds kFresh = std::chrono::minutes(10), kRetry = std::chrono::minutes(1);
constexpr std::chrono::seconds kByItself = std::chrono::hours(6), kSoon = std::chrono::minutes(10); // and after one that did not come whole

// Letters, digits and `more`, at most `most` of them, and at least one: nothing else gets into an address, a path or what
// the seal signs.
bool Plain(std::string_view text, std::string_view more, size_t most) {
    return !text.empty() && text.size() <= most && std::all_of(text.begin(), text.end(), [&](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || more.find(c) != std::string_view::npos;
    });
}

bool IsHash(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// An app's id on the network: 3 to 24 of a-z 0-9.
bool IsApp(std::string_view text) {
    return text.size() >= 3 && Plain(text, "", 24) && std::none_of(text.begin(), text.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

bool IsRepo(std::string_view text) {
    const size_t slash = text.find('/');
    return slash != std::string_view::npos && Plain(text.substr(0, slash), "-", 64) && Plain(text.substr(slash + 1), "-._", 100) &&
           text[slash + 1] != '.';
}

std::optional<ApprovedBuild> ReadBuild(yyjson_val *v) {
    ApprovedBuild b;
    b.app = json::Str(v, "app"), b.version = json::Str(v, "version"), b.repo = json::Str(v, "repo"), b.tag = json::Str(v, "tag");
    if (!IsApp(b.app) || !Plain(b.version, "-.", 47) || !IsRepo(b.repo)) return std::nullopt;
    if (b.tag != b.version && b.tag != "v" + b.version) return std::nullopt;
    yyjson_val *files = json::Get(v, "files"), *file;
    if (!yyjson_is_arr(files)) return std::nullopt;
    size_t i, n;
    yyjson_arr_foreach(files, i, n, file) {
        ApprovedFile f{json::Str(file, "system"), json::Str(file, "name"), json::U64(file, "size"), json::Str(file, "sha256")};
        if (!Plain(f.system, "-", 24) || !Plain(f.name, "-._", 200) || f.name.front() == '.' || !f.size || f.size > kMaxFile || !IsHash(f.sha256)) return std::nullopt;
        b.files.push_back(std::move(f));
    }
    if (b.files.empty() || !Shallow(v)) return std::nullopt;
    b.name = online::CleanText(json::Str(v, "name"), 60);
    b.steamgriddb = json::U64(v, "steamgriddb");
    yyjson_val *authors = json::Get(v, "authors"), *author;
    if (yyjson_is_arr(authors))
        yyjson_arr_foreach(authors, i, n, author) {
            const std::string name = online::CleanText(json::Str(author, "name"), 60);
            if (!name.empty() && b.authors.size() < 200) b.authors += (b.authors.empty() ? "" : ", ") + name;
        }
    b.developer = online::CleanText(json::Str(v, "developer"), 60);
    b.trusted = json::Bool(v, "verified");
    if (b.authors.empty()) b.authors = b.developer;
    if (char *text = yyjson_val_write(v, 0, nullptr)) b.entry = text, std::free(text);
    return b;
}

std::optional<TakenBack> ReadTakenBack(yyjson_val *v, bool paused) {
    TakenBack t;
    t.app = json::Str(v, "app"), t.paused = paused;
    t.reason = online::CleanText(json::Str(v, "reason"), 300);
    if (!IsApp(t.app)) return std::nullopt;
    const std::string scope = json::Str(v, "scope");
    if (scope == "app") return t;
    if (scope != "version") return std::nullopt;
    for (std::string &hash : json::Strings(v, "sha256"))
        if (IsHash(hash)) t.sha256.push_back(std::move(hash));
    if (t.sha256.empty()) return std::nullopt; // an empty list would mean every one
    return t;
}

fs::path ModFolder(const InstallFacts &facts) { return facts.ModsDir() / platform::FromUtf8(facts.game->infinity.mod->id); }

} // namespace

const ApprovedFile *ApprovedBuild::Manifest() const {
    for (const ApprovedFile &f : files)
        if (f.system == "manifest" && f.size <= kMaxManifest) return &f;
    return nullptr;
}

std::string ApprovedBuild::Whose() const { return !developer.empty() ? developer : repo.substr(0, repo.find('/')); }

bool ApprovedBuild::HasFiles() const {
    return std::any_of(files.begin(), files.end(), [](const ApprovedFile &f) { return ParsePlatform(f.system).has_value(); });
}

bool ApprovedBuild::Has(std::string_view sha256) const {
    return std::any_of(files.begin(), files.end(), [&](const ApprovedFile &f) { return f.sha256 == sha256; }) || std::find(pinned.begin(), pinned.end(), sha256) != pinned.end();
}

const ApprovedBuild *ApprovedList::Of(std::string_view app) const {
    for (const ApprovedBuild &b : builds)
        if (b.app == app) return &b;
    return nullptr;
}

const TakenBack *ApprovedList::About(std::string_view app, std::string_view sha256) const {
    // Its app's own: a developer takes back versions of theirs, which can name files that another app has too.
    for (const TakenBack &t : taken_back)
        if (t.app == app && (t.sha256.empty() || std::find(t.sha256.begin(), t.sha256.end(), sha256) != t.sha256.end())) return &t;
    return nullptr;
}

std::string SealText(const ApprovedBuild &build) {
    std::vector<std::string> lines;
    for (const ApprovedFile &f : build.files) lines.push_back(f.sha256 + "  " + std::to_string(f.size) + "  " + f.system + "\n");
    std::sort(lines.begin(), lines.end());
    std::string text = "infinity seal 1\npc\n" + build.app + "\n" + build.version + "\n";
    for (const std::string &line : lines) text += line;
    return text;
}

bool Sealed(const ApprovedBuild &build, const std::string &seal, const std::vector<std::string> &keys) {
    uint8_t sig[64], key[32];
    if (upd_b64url_decode(seal.c_str(), sig, sizeof sig) != sizeof sig) return false;
    const std::string text = SealText(build);
    return std::any_of(keys.begin(), keys.end(), [&](const std::string &k) {
        return upd_b64url_decode(k.c_str(), key, sizeof key) == sizeof key && upd_ed25519_verify(key, text.data(), text.size(), sig);
    });
}

const std::vector<std::string> &SealKeys() {
    // The public half of the key Infinity's owner approves with. Its other half is on no server. Another key goes beside
    // this one first, and this one leaves once everything is sealed with the new one.
    static const std::vector<std::string> keys = {"qPZF8q1NfBZGpqx4O4G2LgqG2gxF2IuK7NbbHZ9TlOM"};
    return keys;
}

SealCheck Seals(const char *key) {
    // Not now: Infinity approves versions by themselves, and nobody signs those. With approval back this is true again, in a
    // launcher that comes out once every version on the list is sealed: it leaves out those that are not.
    // Whose an app is, and whether Infinity knows them, is not in SealText: a seal that is to hold for that needs a new form.
    constexpr bool kNeeded = false;
    return {key ? std::vector<std::string>{key} : SealKeys(), kNeeded};
}

std::optional<ApprovedList> ParseApprovedList(std::string_view text, const SealCheck &seals) {
    const json::Doc doc(text);
    yyjson_val *entries = json::Get(doc.Root(), "builds"), *v;
    if (json::U64(doc.Root(), "format") != 1 || json::Str(doc.Root(), "platform") != "pc" || !yyjson_is_arr(entries)) return std::nullopt;
    ApprovedList list;
    size_t i, n;
    yyjson_arr_foreach(entries, i, n, v) {
        const std::string state = json::Str(v, "state");
        if (state == "withdrawn" || state == "paused") {
            if (auto t = ReadTakenBack(v, state == "paused")) list.taken_back.push_back(std::move(*t));
        } else if (state == "ok") {
            auto b = ReadBuild(v);
            const std::string seal = json::Str(v, "seal");
            if (b && (seal.empty() ? !seals.needed : Sealed(*b, seal, seals.keys))) list.builds.push_back(std::move(*b));
            else log::Info("approved mods: an entry left out ({})", b ? b->app + " " + b->version + " has no good seal" : "not understood");
        }
    }
    return list;
}

std::optional<CrossPlayApps> ParseCrossPlay(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *entries = json::Get(doc.Root(), "patches"), *v;
    if (json::U64(doc.Root(), "format") != 1 || json::Str(doc.Root(), "platform") != "switch" || !yyjson_is_arr(entries)) return std::nullopt;
    CrossPlayApps apps;
    size_t i, n;
    yyjson_arr_foreach(entries, i, n, v)
        if (const std::string app = json::Str(v, "app"); json::Str(v, "state") == "ok" && IsApp(app)) apps.insert(app);
    return apps;
}

std::optional<ReleaseAsset> ApprovedAsset(const ModSpec &mod, const ApprovedList &list, Platform system) {
    const ApprovedBuild *build = mod.app.empty() ? nullptr : list.Of(mod.app);
    if (!build) return std::nullopt;
    for (const ApprovedFile &f : build->files) {
        if (f.system != PlatformName(system) || !mods::HasFormat(f.name, system::ReadableArchiveFormats())) continue;
        if (list.About(build->app, f.sha256)) return std::nullopt; // the list says both: the safe one
        ReleaseAsset out;
        out.repo = build->repo, out.tag = build->tag, out.name = f.name, out.size = f.size, out.sha256 = f.sha256;
        return out;
    }
    return std::nullopt;
}

bool OlderThanTaken(const InstallFacts &facts, const ReleaseAsset &approved) {
    return !facts.mod_taken_version.empty() && update::CompareVersions(update::TagVersion(approved.tag), facts.mod_taken_version) < 0;
}

bool TakesApproved(const InstallFacts &facts, const ReleaseAsset &approved) {
    if (OlderThanTaken(facts, approved)) return false;
    if (!facts.mod_installed) return true;
    if (facts.mod_held) return false;
    if (facts.mod_sha256.empty()) { // not one this launcher took from the list: the player's own, unless the mod was the library's before
        const auto &mod = facts.game->infinity.mod;
        return mod && mod->adopts && (facts.mod_version.empty() || update::CompareVersions(update::TagVersion(approved.tag), facts.mod_version) > 0);
    }
    // what the library remembers of this very folder, where it does: a mod can write anything into its own
    const std::string &has = facts.mod_taken_sha256.empty() ? facts.mod_version : facts.mod_taken_version;
    return update::CompareVersions(update::TagVersion(approved.tag), has) > 0;
}

std::optional<ApprovedRecord> ReadApprovedRecord(const fs::path &mod_dir) {
    std::ifstream in(mod_dir / kApprovedMarker, std::ios::binary);
    ApprovedRecord r;
    if (!std::getline(in, r.sha256) || !std::getline(in, r.version) || !IsHash(r.sha256) || !Plain(r.version, "-.", 47)) return std::nullopt;
    return r;
}

std::string ApprovedRecordText(const ApprovedRecord &record) { return record.sha256 + "\n" + record.version + "\n"; }

namespace {

// One mod's own among those a game was played with: its folder's name, and for another author's its app's too.
std::string AwayName(const ModSpec &mod) { return mod.app.empty() || mod.adopts ? mod.id : mod.app + "." + mod.id; }

} // namespace

fs::path AwayFolder(const InstallFacts &facts) { return facts.install / ".infinity-away" / platform::FromUtf8(AwayName(*facts.game->infinity.mod)); }

bool PutModAway(const InstallFacts &facts, std::string *error) {
    const fs::path place = ModFolder(facts), away = AwayFolder(facts);
    const fs::path leaving = place.parent_path() / platform::FromUtf8(".infinity-away-" + AwayName(*facts.game->infinity.mod));
    fs::path before = away; // one taken back earlier: gone once this one is in its place
    before += ".old";
    std::error_code ec, back;
    // out of its place at once, or not at all (a file of it in use): copied to another disk, half of it could stay behind
    fs::remove_all(leaving, ec);
    fs::rename(place, leaving, ec);
    if (ec) {
        if (error) *error = ec.message();
        return false;
    }
    fs::remove_all(before, ec);
    const bool had = fs::exists(away, ec);
    if (had) fs::rename(away, before, ec);
    else ec.clear();
    if (ec && error) *error = ec.message();
    if (ec || !config::MoveWhole(leaving, away, {}, error)) {
        if (had && !fs::exists(away, back)) fs::rename(before, away, back);
        fs::rename(leaving, place, back);
        return false;
    }
    fs::remove_all(before, ec);
    fs::remove_all(leaving, ec);
    return true;
}

namespace {
std::string ReadWhole(const fs::path &file);
}

ApprovedMods::ApprovedMods(Fetch fetch, fs::path kept, SealCheck seals, FetchManifest manifest, std::string launcher_version, FetchTexts texts, Fetch crossplay)
    : fetch_(std::move(fetch)), manifest_(std::move(manifest)), texts_(std::move(texts)), crossplay_(std::move(crossplay)), kept_(std::move(kept)), seals_(std::move(seals)), version_(std::move(launcher_version)) {
    if (!kept_.empty()) {
        std::ifstream in(kept_, std::ios::binary);
        if (auto last = ParseApprovedList(std::string{std::istreambuf_iterator<char>(in), {}}, seals_)) {
            if (manifest_) ReadKept(*last);
            last->builds.clear(); // what may be installed is for today's list to say
            now_.list = std::make_shared<const ApprovedList>(std::move(*last));
        }
        if (crossplay_)
            if (auto apps = ParseCrossPlay(ReadWhole(KeptCrossPlay()))) now_.crossplay = std::make_shared<const CrossPlayApps>(std::move(*apps));
    }
    worker_ = std::thread([this] { Work(); });
}

ApprovedMods::~ApprovedMods() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void ApprovedMods::Ask(bool again) {
    {
        std::lock_guard lock(mutex_);
        if (now_.phase == update::AskPhase::Checking || (!again && std::chrono::steady_clock::now() < next_)) return;
        now_.phase = update::AskPhase::Checking;
    }
    wake_.notify_all();
}

ApprovedSnapshot ApprovedMods::Snapshot() const {
    std::lock_guard lock(mutex_);
    return now_;
}

void ApprovedMods::Wait(std::chrono::milliseconds most) const {
    std::unique_lock lock(mutex_);
    answered_.wait_for(lock, most, [&] { return now_.phase != update::AskPhase::Checking; });
}

bool ApprovedMods::Stopping() const {
    std::lock_guard lock(mutex_);
    return stop_;
}

bool ApprovedMods::Wanted() const {
    std::lock_guard lock(mutex_);
    return stop_ || now_.phase == update::AskPhase::Checking;
}

fs::path ApprovedMods::KeptApp(const std::string &app) const { return kept_.parent_path() / "approved" / ("app-" + app + ".json"); }
fs::path ApprovedMods::KeptTexts(const std::string &app) const { return kept_.parent_path() / "approved" / ("texts-" + app + ".json"); }
fs::path ApprovedMods::KeptCrossPlay() const { return kept_.parent_path() / "approved" / "crossplay-switch.json"; }

namespace {

// Written beside its place first: it is there whole, or as it was.
bool WriteWhole(const fs::path &file, std::string_view text) {
    fs::path fresh = file;
    fresh += ".new";
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.close();
    if (!out.fail()) fs::rename(fresh, file, ec);
    if (!out.fail() && !ec) return true;
    log::Warning("approved mods: {} could not be written", platform::ToUtf8(file));
    return false;
}

std::string ReadWhole(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

} // namespace

// A list of that one app, its manifest beside it: read back as a list is, held to the same seals.
void ApprovedMods::Keep(const DescribedApp &app) const {
    if (kept_.empty()) return;
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc), *builds = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "format", 1);
    yyjson_mut_obj_add_str(doc, root, "platform", "pc");
    {
        const json::Doc entry(app.build.entry);
        yyjson_mut_arr_append(builds, yyjson_val_mut_copy(doc, entry.Root()));
    }
    yyjson_mut_obj_add_val(doc, root, "builds", builds);
    yyjson_mut_obj_add_strn(doc, root, "manifest", app.manifest.data(), app.manifest.size());
    size_t size = 0;
    char *text = yyjson_mut_write(doc, 0, &size);
    if (text) WriteWhole(KeptApp(app.build.app), {text, size});
    std::free(text);
    yyjson_mut_doc_free(doc);
}

namespace {

bool IsThat(const std::string &text, const ApprovedFile &file) {
    if (text.size() != file.size) return false;
    system::Sha256 sha;
    sha.Update(text.data(), text.size());
    return sha.FinalHex() == file.sha256;
}

// The files a manifest names for its recomp.
std::vector<std::string> PinnedFiles(const std::string &manifest) {
    std::vector<std::string> out;
    const json::Doc doc(manifest);
    size_t i, n, j, m;
    yyjson_val *system, *list, *file;
    yyjson_obj_foreach(json::Get(doc.Root(), "packages"), i, n, system, list)
        yyjson_arr_foreach(list, j, m, file) out.push_back(json::Str(file, "sha256"));
    return out;
}

} // namespace

void ApprovedMods::ReadKept(const ApprovedList &last) {
    std::vector<DescribedApp> apps;
    std::error_code ec;
    std::vector<fs::path> files;
    for (auto it = fs::directory_iterator(kept_.parent_path() / "approved", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (const std::string name = platform::ToUtf8(it->path().filename()); name.starts_with("app-") && name.ends_with(".json")) files.push_back(it->path());
    std::sort(files.begin(), files.end());
    for (const fs::path &file : files) {
        const std::string text = ReadWhole(file);
        const auto kept = ParseApprovedList(text, seals_);
        if (!kept || kept->builds.size() != 1 || file != KeptApp(kept->builds.front().app)) continue;
        const json::Doc doc(text);
        DescribedApp app{kept->builds.front(), json::Str(doc.Root(), "manifest"), last.Of(kept->builds.front().app) != nullptr};
        const ApprovedFile *manifest = app.build.Manifest();
        if (!manifest || !IsThat(app.manifest, *manifest) || !ReadableManifest(app.build, app.manifest, version_, nullptr)) continue;
        apps.push_back(std::move(app));
    }
    // the list's order: its first mod for a game is the one a new player gets
    const auto place = [&](const DescribedApp &a) {
        const auto at = std::find_if(last.builds.begin(), last.builds.end(), [&](const ApprovedBuild &b) { return b.app == a.build.app; });
        return at - last.builds.begin();
    };
    std::stable_sort(apps.begin(), apps.end(), [&](const DescribedApp &a, const DescribedApp &b) { return place(a) < place(b); });
    AppTextsByApp texts;
    for (const DescribedApp &a : apps)
        if (const auto file = TextsFile(a.manifest))
            if (const std::string text = ReadWhole(KeptTexts(a.build.app)); IsThat(text, *file)) texts.emplace(a.build.app, std::make_shared<const AppTexts>(AppTexts{file->sha256, ReadAppTexts(text).languages}));
    now_.apps = std::make_shared<const std::vector<DescribedApp>>(std::move(apps));
    now_.texts = std::make_shared<const AppTextsByApp>(std::move(texts));
}

bool ApprovedMods::TakeTexts() {
    const ApprovedSnapshot now = Snapshot();
    if (!texts_ || !now.apps) return true;
    AppTextsByApp texts;
    bool whole = true;
    for (const DescribedApp &a : *now.apps) {
        const auto file = TextsFile(a.manifest);
        if (!file) continue;
        const auto had = now.texts ? now.texts->find(a.build.app) : AppTextsByApp::const_iterator();
        const bool has = now.texts && had != now.texts->end();
        if (has && had->second->sha256 == file->sha256) {
            texts.insert(*had);
            continue;
        }
        if (a.listed && whole && !Wanted()) { // no answer for one: none for the others
            const auto text = texts_(a.build, *file);
            if (text && IsThat(*text, *file)) {
                std::string wrong;
                texts.emplace(a.build.app, std::make_shared<const AppTexts>(AppTexts{file->sha256, ReadAppTexts(*text, &wrong).languages}));
                if (!wrong.empty()) log::Info("approved mods: the texts of {} {}: {}", a.build.app, a.build.version, wrong);
                if (!kept_.empty()) WriteWhole(KeptTexts(a.build.app), *text);
                continue;
            }
            log::Info("approved mods: the texts of {} {} {}", a.build.app, a.build.version, text ? "are another file" : "did not come");
            if (!text) whole = false;
        }
        if (has) texts.insert(*had); // the version before said most of it too
    }
    std::lock_guard lock(mutex_);
    if (!(now_.texts && *now_.texts == texts) && !(!now_.texts && texts.empty())) now_.texts = std::make_shared<const AppTextsByApp>(std::move(texts));
    return whole;
}

bool ApprovedMods::TakeCrossPlay() {
    if (!crossplay_ || Wanted()) return true;
    const auto text = crossplay_();
    if (!text) return false;
    auto apps = text->empty() ? std::optional<CrossPlayApps>(std::in_place) : ParseCrossPlay(*text); // "": a network without that list
    if (!apps) {
        log::Info("approved mods: who plays with a Nintendo Switch is not told");
        return true;
    }
    const auto before = Snapshot().crossplay;
    if (before && *before == *apps) return true;
    if (!kept_.empty()) WriteWhole(KeptCrossPlay(), *text);
    std::lock_guard lock(mutex_);
    now_.crossplay = std::make_shared<const CrossPlayApps>(std::move(*apps));
    return true;
}

void ApprovedMods::UseLibrary(const PackSet *library) {
    std::lock_guard lock(library_mutex_);
    library_ = library;
}

// A version that finds no place in the library does not take the one that has: the player keeps the game as it is.
bool ApprovedMods::Joins(const DescribedApp &now, const DescribedApp &old, const std::vector<DescribedApp> &apps, std::string *why) const {
    std::lock_guard lock(library_mutex_);
    return !library_ || JoinsLibrary(now, apps, *library_, why) || !JoinsLibrary(old, apps, *library_, nullptr);
}

bool ApprovedMods::Describe(ApprovedList &list, std::vector<DescribedApp> &apps) {
    const std::shared_ptr<const std::vector<DescribedApp>> before = Snapshot().apps;
    const auto had = [&](const std::string &app) -> const DescribedApp * {
        if (before)
            for (const DescribedApp &a : *before)
                if (a.build.app == app) return &a;
        return nullptr;
    };
    bool whole = true;
    std::erase_if(list.builds, [&](const ApprovedBuild &build) {
        const ApprovedFile *file = build.Manifest();
        if (!file) return false; // an entry from before the manifests: for a game that names its app itself
        const DescribedApp *old = had(build.app);
        DescribedApp now{build, {}, true};
        if (old && IsThat(old->manifest, *file)) now.manifest = old->manifest;
        else if (whole && !Stopping()) { // no answer for one: none for the others
            const auto text = manifest_(build.app, file->sha256);
            if (text && IsThat(*text, *file)) now.manifest = *text;
            else if (!text) whole = false;
            if (now.manifest.empty()) log::Info("approved mods: the infinity.json of {} {} {}", build.app, build.version, text ? "is another file" : "did not come");
        }
        std::string why;
        if (!now.manifest.empty() && ReadableManifest(build, now.manifest, version_, &why)) {
            if (!build.HasFiles()) now.build.pinned = PinnedFiles(now.manifest);
            apps.push_back(std::move(now));
            return false;
        }
        if (!why.empty()) log::Info("approved mods: {} {} stays as it was: {}", build.app, build.version, why);
        if (old) apps.push_back({old->build, old->manifest, true});
        return true;
    });
    if (before)
        for (const DescribedApp &a : *before)
            if (std::none_of(apps.begin(), apps.end(), [&](const DescribedApp &b) { return b.build.app == a.build.app; }))
                apps.push_back({a.build, a.manifest, false});
    // each new version's place, among the others as they are now
    for (DescribedApp &now : apps) {
        const DescribedApp *old = now.listed ? had(now.build.app) : nullptr;
        if (!now.listed || (old && old->build.entry == now.build.entry && old->manifest == now.manifest)) continue;
        std::string why;
        if (!old || Joins(now, *old, apps, &why)) {
            Keep(now);
            continue;
        }
        log::Info("approved mods: {} {} stays as it was: {}", now.build.app, now.build.version, why);
        std::erase_if(list.builds, [&](const ApprovedBuild &b) { return b.app == now.build.app; });
        now = {old->build, old->manifest, true};
    }
    for (ApprovedBuild &b : list.builds)
        for (const DescribedApp &a : apps)
            if (a.listed && a.build.app == b.app) b.pinned = a.build.pinned;
    return whole;
}

void ApprovedMods::Work() {
    int missed = 0;
    std::unique_lock lock(mutex_);
    for (;;) {
        const auto asked = [&] { return stop_ || now_.phase == update::AskPhase::Checking; };
        if (!due_) wake_.wait(lock, asked);
        else if (!wake_.wait_until(lock, *due_, asked)) now_.phase = update::AskPhase::Checking;
        if (stop_) return;
        lock.unlock();
        const auto text = fetch_();
        auto list = text ? ParseApprovedList(*text, seals_) : std::nullopt;
        if (list) log::Info("approved mods: {} approved, {} taken back", list->builds.size(), list->taken_back.size());
        else log::Info("approved mods: {}", text ? "the answer is not a list" : "the list did not come");
        if (list && !kept_.empty()) {
            WriteWhole(kept_, *text);
        }
        std::vector<DescribedApp> apps;
        const bool whole = !list || !manifest_ || Describe(*list, apps);
        lock.lock();
        now_.phase = list ? update::AskPhase::Known : update::AskPhase::Failed; // the last list stays
        if (list) {
            now_.whole = whole;
            now_.list = std::make_shared<const ApprovedList>(std::move(*list));
            if (manifest_ && !(now_.apps && *now_.apps == apps)) now_.apps = std::make_shared<const std::vector<DescribedApp>>(std::move(apps));
        }
        const bool list_came = now_.phase == update::AskPhase::Known, good = list_came && whole;
        const auto now = std::chrono::steady_clock::now();
        next_ = now + (good ? kFresh : kRetry), due_ = now + (good ? kByItself : kSoon);
        answered_.notify_all();
        lock.unlock();
        const bool texts = TakeTexts(), crossplay = !list_came || TakeCrossPlay();
        missed = texts && crossplay ? 0 : missed + 1; // each time later: the whole list is asked for with them
        lock.lock();
        if (missed) due_ = std::min(*due_, std::chrono::steady_clock::now() + kSoon * (1 << std::min(missed - 1, 5)));
    }
}

std::string ApproverIdentity() {
    const char *test = std::getenv("INFINITY_IDENTITY");
    return test && *test ? online::NormalizeServiceUrl(test) : std::string(online::OfficialIdentity());
}

namespace {

std::optional<std::string> Get(const std::string &identity, const std::string &path, size_t most, int patience = 10) {
    std::string body;
    int status = 0;
    bool longer = false;
    system::HttpStreamHandlers h;
    h.allow_http = identity.starts_with("http://"); // a test server's
    h.patience = patience;
    h.on_response = [&](int s, uint64_t length) {
        status = s;
        longer = s == 200 && length > most;
        return s == 200 && !longer;
    };
    h.on_data = [&](const char *data, size_t size) {
        longer = body.size() + size > most;
        if (longer) return false;
        body.append(data, size);
        return true;
    };
    const auto r = system::HttpGetStream(identity + path, 0, h);
    if (longer || status == 404 || status == 410 || status == 451) return std::string(); // an answer: it is not to be had
    if (status != 200 || r.aborted || !r.error.empty()) return std::nullopt;
    return body;
}

} // namespace

std::optional<std::string> FetchApproved(const std::string &identity) { return Get(identity, "/identity/v1/builds/pc", kMaxBytes); }

std::optional<std::string> FetchCrossPlay(const std::string &identity) { return Get(identity, "/identity/v1/crossplay/switch", kMaxBytes); }

std::optional<std::string> FetchApprovedManifest(const std::string &identity, const std::string &app, const std::string &sha256) {
    return Get(identity, "/identity/v1/builds/pc/" + app + "/" + sha256 + ".json", kMaxManifest);
}

std::optional<std::string> FetchReleaseFile(const ApprovedBuild &build, const ApprovedFile &file) {
    ReleaseAsset asset;
    asset.repo = build.repo, asset.tag = build.tag, asset.name = file.name;
    return Get(asset.Url(), "", static_cast<size_t>(std::min<uint64_t>(file.size, kMaxTexts)), 30);
}

std::unique_ptr<ApprovedMods> MakeApprovedMods(const fs::path &data_dir, std::string launcher_version, bool online, SealCheck seals) {
    return std::make_unique<ApprovedMods>(
        [online] { return online ? FetchApproved(ApproverIdentity()) : std::nullopt; }, data_dir.empty() ? fs::path() : data_dir / "approved-mods.json", std::move(seals),
        [online](const std::string &app, const std::string &sha256) { return online ? FetchApprovedManifest(ApproverIdentity(), app, sha256) : std::nullopt; },
        std::move(launcher_version), [online](const ApprovedBuild &build, const ApprovedFile &file) { return online ? FetchReleaseFile(build, file) : std::nullopt; },
        [online] { return online ? FetchCrossPlay(ApproverIdentity()) : std::nullopt; });
}

} // namespace infinity::core::games
