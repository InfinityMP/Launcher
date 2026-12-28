#include "core/games/AppExtras.h"

#include <algorithm>

#include "core/games/JsonRead.h"
#include "core/games/NetworkNames.h"
#include "core/online/Untrusted.h"

namespace infinity::core::games {

namespace {

constexpr size_t kMostTools = 12;

// A file of a release, as far as an address and a file name may go. Its size and hash are the caller's to ask for.
std::optional<ReleaseAsset> ReadFile(yyjson_val *v) {
    ReleaseAsset f;
    f.repo = json::Str(v, "repo"), f.tag = json::Str(v, "tag"), f.name = json::Str(v, "name");
    f.size = json::U64(v, "size"), f.sha256 = json::Str(v, "sha256");
    if (!IsRepo(f.repo) || !Plain(f.tag, "-._+/", 100) || f.tag.find("..") != std::string::npos) return std::nullopt;
    if (!Plain(f.name, "-._+@", 200) || f.name.front() == '.' || f.name.back() == '.') return std::nullopt;
    if (!f.sha256.empty() && !IsHash(f.sha256)) return std::nullopt;
    return f;
}

bool IsPage(std::string_view url) {
    return url.starts_with("https://") && url.size() > 8 && url.size() <= 2000 &&
           std::all_of(url.begin(), url.end(), [](char c) { return c > ' ' && c < 0x7F && c != '"' && c != '<' && c != '>' && c != '\\'; });
}

std::optional<AppTool> ReadTool(yyjson_val *v) {
    AppTool t;
    t.id = json::Str(v, "id"), t.icon = json::Str(v, "icon"), t.url = json::Str(v, "url");
    t.name = online::CleanText(json::Str(v, "name"), 60), t.about = online::CleanText(json::Str(v, "about"), 300);
    yyjson_val *file = json::Get(v, "file");
    if (!Plain(t.id, "-", 40) || t.name.empty() || t.url.empty() == !yyjson_is_obj(file)) return std::nullopt; // one of the two
    if (!t.url.empty()) return IsPage(t.url) ? std::optional(t) : std::nullopt;
    auto f = ReadFile(file);
    if (!f) return std::nullopt;
    t.file = std::move(*f);
    t.file.sha256.clear(); // told for nearly every file, and not held to: a tool is taken as its developer lists it
    return t;
}

void ReadCrossPlay(yyjson_val *list, AppExtras &out) {
    size_t i, n, j, m;
    yyjson_val *p, *file;
    yyjson_arr_foreach(list, i, n, p) {
        const std::string platform = json::Str(p, "platform");
        if (platform == "switch") out.on_switch = true;
        yyjson_val *files = json::Get(p, "files");
        if (platform != "ps5" || !yyjson_is_arr(files)) continue;
        yyjson_arr_foreach(files, j, m, file) {
            const auto system = ParsePlatform(json::Str(file, "system"));
            auto f = ReadFile(file);
            if (system && f && f->size && !f->sha256.empty() && !out.Ps5Program(*system)) out.on_ps5.push_back({*system, std::move(*f)});
        }
    }
}

// The Switch app's own list: the apps with a version of their patch there.
std::optional<ExtrasByApp> ReadSwitchList(yyjson_val *root) {
    yyjson_val *entries = json::Get(root, "patches"), *v;
    if (json::Str(root, "platform") != "switch" || !yyjson_is_arr(entries)) return std::nullopt;
    ExtrasByApp out;
    size_t i, n;
    yyjson_arr_foreach(entries, i, n, v)
        if (const std::string app = json::Str(v, "app"); json::Str(v, "state") == "ok" && IsApp(app)) out[app].app = app, out[app].on_switch = true;
    return out;
}

} // namespace

const ReleaseAsset *AppExtras::Ps5Program(Platform system) const {
    for (const ConsoleProgram &p : on_ps5)
        if (p.system == system) return &p.file;
    return nullptr;
}

std::optional<ExtrasByApp> ParseExtras(std::string_view text) {
    const json::Doc doc(text);
    if (json::U64(doc.Root(), "format") != 1) return std::nullopt;
    yyjson_val *apps = json::Get(doc.Root(), "apps"), *v, *tool;
    if (!yyjson_is_arr(apps)) return ReadSwitchList(doc.Root());
    ExtrasByApp out;
    size_t i, n, j, m;
    yyjson_arr_foreach(apps, i, n, v) {
        AppExtras extras;
        extras.app = json::Str(v, "app");
        if (!IsApp(extras.app)) continue;
        if (yyjson_val *list = json::Get(v, "crossplay"); yyjson_is_arr(list)) ReadCrossPlay(list, extras);
        if (yyjson_val *tools = json::Get(v, "tools"); yyjson_is_arr(tools))
            yyjson_arr_foreach(tools, j, m, tool) {
                auto t = ReadTool(tool);
                const bool known = t && std::any_of(extras.tools.begin(), extras.tools.end(), [&](const AppTool &o) { return o.id == t->id; });
                if (t && !known && extras.tools.size() < kMostTools) extras.tools.push_back(std::move(*t));
            }
        if (extras.CrossPlay() || !extras.tools.empty()) out.insert_or_assign(extras.app, std::move(extras));
    }
    return out;
}

} // namespace infinity::core::games