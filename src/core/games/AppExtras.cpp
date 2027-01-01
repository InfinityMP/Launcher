#include "core/games/AppExtras.h"

#include <algorithm>

#include "core/games/AppFiles.h"
#include "core/games/InstallInspector.h"
#include "core/games/JsonRead.h"
#include "core/games/NetworkNames.h"
#include "core/online/Untrusted.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"

namespace infinity::core::games {

namespace {

constexpr size_t kMostTools = 12;

// What else the list tells of a file (its release, its size, its hash) is left alone: ListedFile.
std::optional<ListedFile> ReadFile(yyjson_val *v) {
    ListedFile f;
    f.repo = json::Str(v, "repo"), f.name = json::Str(v, "name");
    if (!IsRepo(f.repo) || !Plain(f.name, "-._+@", 200)) return std::nullopt;
    if (const std::string system = json::Str(v, "system"); !system.empty())
        if (f.system = ParsePlatform(system); !f.system) return std::nullopt;
    return f;
}

// A program that came with the game: {"system","in":"recomp" or "mod","path"}.
std::optional<ListedFile> ReadInside(yyjson_val *v) {
    ListedFile f;
    const std::string in = json::Str(v, "in");
    f.system = ParsePlatform(json::Str(v, "system"));
    f.name = json::Str(v, "path");
    if (!f.system || (in != "recomp" && in != "mod")) return std::nullopt;
    f.in = in == "mod" ? ListedFile::In::Mod : ListedFile::In::Recomp;
    const bool plain = !f.name.empty() && f.name.size() <= 200 && std::none_of(f.name.begin(), f.name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == '\\'; });
    if (!plain || system::SafeRelative(f.name, "").empty()) return std::nullopt; // never out of its folder
    if (*f.system == Platform::WindowsX64 && !IsProgramOf(f.name, *f.system)) return std::nullopt;
    return f;
}

// Programs, one for each system.
std::vector<ListedFile> ReadPrograms(yyjson_val *list) {
    std::vector<ListedFile> out;
    size_t i, n;
    yyjson_val *v;
    if (!yyjson_is_arr(list)) return out;
    yyjson_arr_foreach(list, i, n, v) {
        auto f = json::Get(v, "in") ? ReadInside(v) : ReadFile(v);
        const bool known = f && std::any_of(out.begin(), out.end(), [&](const ListedFile &o) { return o.system == f->system; });
        if (f && !known) f->program = true, out.push_back(std::move(*f));
    }
    return out;
}

bool IsPage(std::string_view url) {
    return url.starts_with("https://") && url.size() > 8 && url.size() <= 2000 &&
           std::all_of(url.begin(), url.end(), [](char c) { return c > ' ' && c < 0x7F && c != '"' && c != '<' && c != '>' && c != '\\'; });
}

std::optional<AppTool> ReadTool(yyjson_val *v) {
    AppTool t;
    t.id = json::Str(v, "id"), t.icon = json::Str(v, "icon"), t.url = json::Str(v, "url");
    t.name = online::CleanText(json::Str(v, "name"), 60), t.about = online::CleanText(json::Str(v, "about"), 300);
    t.files = ReadPrograms(json::Get(v, "files"));
    if (yyjson_val *file = json::Get(v, "file"); t.files.empty() && yyjson_is_obj(file)) // no program: for any system
        if (auto f = ReadFile(file)) t.files.push_back(std::move(*f));
    if (!Plain(t.id, "-", 40) || t.name.empty() || t.url.empty() == t.files.empty()) return std::nullopt; // one of the two
    if (!t.url.empty() && !IsPage(t.url)) return std::nullopt;
    return t;
}

void ReadCrossPlay(yyjson_val *list, AppExtras &out) {
    size_t i, n;
    yyjson_val *p;
    yyjson_arr_foreach(list, i, n, p) {
        const std::string platform = json::Str(p, "platform");
        if (platform == "switch") out.on_switch = true;
        if (platform != "ps5") continue;
        out.on_ps5 = ReadPrograms(json::Get(p, "files"));
        std::erase_if(out.on_ps5, [](const ListedFile &f) { return f.in != ListedFile::In::Release; }); // Launch gets the latest release's
    }
}

// The consoles whose players only meet each other, beside "crossplay": a launcher from before this list says nothing of them.
void ReadApart(yyjson_val *list, AppExtras &out) {
    size_t i, n;
    yyjson_val *p;
    yyjson_arr_foreach(list, i, n, p)
        if (json::Str(p, "platform") == "switch") out.switch_apart = !out.on_switch;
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

const ListedFile *FileFor(const std::vector<ListedFile> &files, Platform system) {
    const ListedFile *any = nullptr;
    for (const ListedFile &f : files) {
        if (f.system == system) return &f;
        if (!f.system) any = &f;
    }
    return any;
}

std::filesystem::path InsideOf(const InstallFacts &facts, const ListedFile &file) {
    if (file.in == ListedFile::In::Release || !facts.game) return {};
    std::filesystem::path folder = facts.install;
    if (file.in == ListedFile::In::Mod) {
        if (!facts.game->infinity.mod || !facts.mod_installed) return {};
        folder = facts.ModsDir() / platform::FromUtf8(facts.game->infinity.mod->id);
    }
    const std::filesystem::path relative = system::SafeRelative(file.name, "");
    std::error_code ec;
    return !folder.empty() && !relative.empty() && std::filesystem::is_regular_file(folder / relative, ec) ? folder / relative : std::filesystem::path();
}

std::vector<AppTool> AppExtras::ToolsFor(Platform system) const {
    std::vector<AppTool> out;
    for (const AppTool &t : tools)
        if (!t.url.empty() || FileFor(t.files, system)) out.push_back(t);
    return out;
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
        if (yyjson_val *list = json::Get(v, "apart"); yyjson_is_arr(list)) ReadApart(list, extras);
        if (yyjson_val *tools = json::Get(v, "tools"); yyjson_is_arr(tools))
            yyjson_arr_foreach(tools, j, m, tool) {
                auto t = ReadTool(tool);
                const bool known = t && std::any_of(extras.tools.begin(), extras.tools.end(), [&](const AppTool &o) { return o.id == t->id; });
                if (t && !known && extras.tools.size() < kMostTools) extras.tools.push_back(std::move(*t));
            }
        if (extras.Consoles() || !extras.tools.empty()) out.insert_or_assign(extras.app, std::move(extras));
    }
    return out;
}

} // namespace infinity::core::games