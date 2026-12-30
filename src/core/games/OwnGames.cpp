#include "core/games/OwnGames.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>

#include "core/games/GameDescriptor.h"
#include "core/games/JsonRead.h"
#include "core/games/Placeholders.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr const char *kManifest = "recomplauncher.json", *kProfile = "infinity.json";
constexpr std::string_view kPrefix = "own-";

bool Write(const fs::path &file, std::string_view bytes) {
    fs::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out.flush()) return false;
    }
    std::error_code ec;
    fs::rename(temp, file, ec);
    return !ec;
}

std::string ReadText(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    return std::move(text).str();
}

std::string LowerExtension(const fs::path &file) {
    std::string ext = platform::ToUtf8(file.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

constexpr uintmax_t kMaxManifest = 4 * 1024 * 1024;

std::string FolderText(const fs::path &folder) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(folder / kManifest, ec);
    return ec || size > kMaxManifest ? std::string() : ReadText(folder / kManifest);
}

std::string Written(yyjson_mut_doc *doc) {
    size_t size = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &size);
    std::string out = text ? std::string(text, size) : std::string();
    free(text);
    return out;
}

using MutDoc = std::unique_ptr<yyjson_mut_doc, void (*)(yyjson_mut_doc *)>;
MutDoc Copied(const json::Doc &doc) {
    MutDoc out(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
    if (doc.Root()) yyjson_mut_doc_set_root(out.get(), yyjson_val_mut_copy(out.get(), doc.Root()));
    return out;
}
void Replace(yyjson_mut_doc *doc, yyjson_mut_val *object, const char *key, yyjson_mut_val *value) {
    yyjson_mut_obj_remove_key(object, key);
    yyjson_mut_obj_add_val(doc, object, key, value);
}

// The folder's manifest with the player's own words over it: the name, the program and its arguments. "" when they do not go
// together.
std::string Guided(const std::string &ours, const std::string &folders, const fs::path &folder) {
    const json::Doc own(ours), theirs(folders);
    const auto manifest = ParseRecompManifest(folders, nullptr);
    if (!manifest || !own.Root()) return {};
    std::vector<std::string> programs = json::Strings(json::Get(own.Root(), "start"), "program");
    if (programs.empty()) return {};
    // one its manifest names: the others it names still count (a new version may start with another of them)
    const Placeholders places(folder);
    const fs::path chosen = places.Path(programs.front()).lexically_normal();
    const auto &named = manifest->start.program;
    if (std::any_of(named.begin(), named.end(), [&](const std::string &p) { return places.Path(p).lexically_normal() == chosen; }))
        for (const std::string &p : named)
            if (places.Path(p).lexically_normal() != chosen) programs.push_back(p);
    const MutDoc doc = Copied(theirs);
    yyjson_mut_val *root = yyjson_mut_doc_get_root(doc.get()), *start = yyjson_mut_obj_get(root, "start");
    yyjson_mut_val *program = yyjson_mut_arr(doc.get());
    for (const std::string &p : programs) yyjson_mut_arr_add_strncpy(doc.get(), program, p.data(), p.size());
    Replace(doc.get(), start, "program", program);
    if (yyjson_val *args = json::Get(json::Get(own.Root(), "start"), "args")) Replace(doc.get(), start, "args", yyjson_val_mut_copy(doc.get(), args));
    for (const char *key : {"name", "repo"})
        if (yyjson_val *value = json::Get(own.Root(), key)) Replace(doc.get(), root, key, yyjson_val_mut_copy(doc.get(), value));
    return Written(doc.get());
}

// A JSON object being written.
class Object {
  public:
    Object() : doc_(yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free), root_(yyjson_mut_obj(doc_.get())) { yyjson_mut_doc_set_root(doc_.get(), root_); }
    yyjson_mut_val *Root() { return root_; }
    yyjson_mut_val *Child(const char *key) {
        yyjson_mut_val *child = yyjson_mut_obj(doc_.get());
        yyjson_mut_obj_add_val(doc_.get(), root_, key, child);
        return child;
    }
    void Put(yyjson_mut_val *to, const char *key, const std::string &text) { yyjson_mut_obj_add_strncpy(doc_.get(), to, key, text.data(), text.size()); }
    void Put(yyjson_mut_val *to, const char *key, const std::vector<std::string> &texts) {
        yyjson_mut_val *list = yyjson_mut_arr(doc_.get());
        for (const std::string &t : texts) yyjson_mut_arr_add_strncpy(doc_.get(), list, t.data(), t.size());
        yyjson_mut_obj_add_val(doc_.get(), to, key, list);
    }
    void Put(yyjson_mut_val *to, const char *key, int number) { yyjson_mut_obj_add_int(doc_.get(), to, key, number); }
    void Put(yyjson_mut_val *to, const char *key, bool on) { yyjson_mut_obj_add_bool(doc_.get(), to, key, on); }
    std::string Text() const { return Written(doc_.get()); }

  private:
    std::unique_ptr<yyjson_mut_doc, void (*)(yyjson_mut_doc *)> doc_;
    yyjson_mut_val *root_;
};

// The program as the manifest names it: from the folder, or its whole path when it is not in it.
std::string Named(const fs::path &program, const fs::path &folder) {
    const fs::path inside = fs::absolute(program).lexically_normal().lexically_relative(fs::absolute(folder).lexically_normal());
    const std::u8string text = inside.empty() || *inside.begin() == ".." ? program.generic_u8string() : inside.generic_u8string();
    return {reinterpret_cast<const char *>(text.data()), text.size()};
}

} // namespace

std::vector<std::string> SplitArguments(std::string_view line) {
    std::vector<std::string> out;
    std::string word;
    bool in_word = false, quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '\\' && i + 1 < line.size() && line[i + 1] == '"') word += '"', in_word = true, ++i;
        else if (c == '"') quoted = !quoted, in_word = true;
        else if (!quoted && (c == ' ' || c == '\t')) {
            if (in_word) out.push_back(std::move(word));
            word.clear(), in_word = false;
        } else word += c, in_word = true;
    }
    if (in_word) out.push_back(std::move(word));
    return out;
}

std::string JoinArguments(const std::vector<std::string> &arguments) {
    std::string out;
    for (const std::string &argument : arguments) {
        if (!out.empty()) out += ' ';
        const bool quotes = argument.empty() || argument.find_first_of(" \t") != std::string::npos;
        if (quotes) out += '"';
        for (const char c : argument) {
            if (c == '"') out += '\\';
            out += c;
        }
        if (quotes) out += '"';
    }
    return out;
}

std::string ColourCode(std::string_view typed) {
    while (!typed.empty() && typed.front() == ' ') typed.remove_prefix(1);
    while (!typed.empty() && typed.back() == ' ') typed.remove_suffix(1);
    if (typed.starts_with('#')) typed.remove_prefix(1);
    if (typed.size() != 6 || !std::all_of(typed.begin(), typed.end(), [](unsigned char c) { return std::isxdigit(c); })) return {};
    std::string out = "#";
    for (const char c : typed) out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

fs::path OnlyProgram(const fs::path &folder) {
    static constexpr std::string_view kOthers[] = {"unins", "crash", "setup", "install", "redist", "update"}; // beside a game, not it
    fs::path only;
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code not_one;
        if (!it->is_regular_file(not_one)) continue;
        const std::string ext = LowerExtension(it->path());
#if defined(_WIN32)
        if (ext != ".exe") continue;
#else
        if (ext != ".exe" && ext != ".appimage" && ext != ".x86_64") continue;
#endif
        std::string name = platform::ToUtf8(it->path().stem());
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (std::any_of(std::begin(kOthers), std::end(kOthers), [&](std::string_view other) { return name.find(other) != std::string::npos; })) continue;
        if (!only.empty()) return {};
        only = it->path();
    }
    return only;
}

std::optional<RecompManifest> FolderManifest(const fs::path &folder) {
    const std::string text = FolderText(folder);
    return text.empty() ? std::nullopt : ParseRecompManifest(text, nullptr);
}

fs::path GuidedProgram(const RecompManifest &manifest, const fs::path &folder) {
    std::vector<std::string> programs = manifest.start.program; // those made for this system first
    std::stable_partition(programs.begin(), programs.end(), [](const std::string &p) {
        const std::string ext = LowerExtension(platform::FromUtf8(p));
#if defined(_WIN32)
        return ext == ".exe" || ext == ".cmd" || ext == ".bat";
#else
        return ext != ".exe" && ext != ".cmd" && ext != ".bat";
#endif
    });
    const fs::path program = Placeholders(folder).Program(programs).lexically_normal();
    std::error_code ec;
    return manifest.prepare || fs::is_regular_file(program, ec) ? program : fs::path();
}

std::string OwnGames::NewId(std::string_view name) const {
    std::string id(kPrefix);
    for (const char c : name) {
        const auto u = static_cast<unsigned char>(c);
        if (id.size() >= 32) break;
        if (u < 0x80 && std::isalnum(u)) id += static_cast<char>(std::tolower(u));
        else if (id.back() != '-') id += '-';
    }
    while (id.back() == '-') id.pop_back();
    if (id.size() < kPrefix.size()) id = "own-game"; // a name with no letter of these
    std::error_code ec;
    std::string free = id;
    for (int n = 2; fs::exists(dir_ / free, ec); ++n) free = id + "-" + std::to_string(n);
    return free;
}

bool OwnGames::Save(const OwnGame &game, const OwnArt &art) const {
    if (!ValidPackId(game.id) || !game.id.starts_with(kPrefix)) return false;
    const std::string repo = "own/" + game.id; // both files name one; nothing is ever asked for there
    Object manifest;
    manifest.Put(manifest.Root(), "format", 1);
    manifest.Put(manifest.Root(), "name", game.name);
    manifest.Put(manifest.Root(), "repo", repo);
    yyjson_mut_val *start = manifest.Child("start");
    manifest.Put(start, "program", std::vector<std::string>{Named(game.program, game.folder)});
    manifest.Put(start, "args", game.arguments);
    Object profile;
    profile.Put(profile.Root(), "id", game.id);
    profile.Put(profile.Root(), "name", game.name);
    profile.Put(profile.Root(), "repo", repo);
    profile.Put(profile.Root(), "own", true);
    if (game.guided) profile.Put(profile.Root(), "guided", true);
    if (!game.accent.empty()) profile.Put(profile.Root(), "accent", game.accent);

    const fs::path dir = dir_ / game.id;
    std::error_code ec;
    fs::create_directories(dir / "art", ec);
    for (const auto &[kind, bytes] : art) {
        if (!ValidPackId(kind)) continue;
        const char *ext = bytes.starts_with("\xFF\xD8") ? ".jpg" : ".png";
        if (!bytes.empty() && !Write(dir / "art" / (kind + ext), bytes)) return false;
        for (const char *other : {".png", ".jpg"})
            if (bytes.empty() || std::string_view(other) != ext) fs::remove(dir / "art" / (kind + other), ec);
    }
    return Write(dir / kManifest, manifest.Text()) && Write(dir / kProfile, profile.Text());
}

std::optional<OwnGame> OwnGames::Read(const std::string &id, const fs::path &folder) const {
    if (!ValidPackId(id)) return std::nullopt;
    const json::Doc manifest(ReadText(dir_ / id / kManifest)), profile(ReadText(dir_ / id / kProfile));
    yyjson_val *start = json::Get(manifest.Root(), "start");
    const std::vector<std::string> program = json::Strings(start, "program");
    if (json::Str(profile.Root(), "id") != id || program.empty()) return std::nullopt;
    OwnGame game;
    game.id = id;
    game.name = json::Str(profile.Root(), "name");
    game.folder = folder;
    game.program = (folder / platform::FromUtf8(program.front())).lexically_normal(); // a whole path stays itself
    game.arguments = json::Strings(start, "args");
    game.accent = ColourCode(json::Str(profile.Root(), "accent"));
    game.guided = json::Bool(profile.Root(), "guided");
    return game;
}

void OwnGames::Remove(const std::string &id) const {
    if (!ValidPackId(id) || !id.starts_with(kPrefix)) return;
    std::error_code ec;
    fs::remove_all(dir_ / id, ec);
    if (ec) log::Warning("own games: {} not removed: {}", id, ec.message());
}

// A guided one whose folder has no manifest (any more, or while its disk is away) is as the player said, and no more.
void OwnGames::AddTo(PackSet &packs, const std::vector<Placed> &games) const {
    for (const Placed &game : games) {
        if (!game.id.starts_with(kPrefix) || packs.Find(game.id)) continue;
        const auto guide = [&](std::string &manifest, std::string &profile) {
            const json::Doc doc(profile);
            if (!json::Bool(doc.Root(), "guided")) return;
            const MutDoc changed = Copied(doc);
            yyjson_mut_val *root = yyjson_mut_doc_get_root(changed.get());
            if (std::string text = Guided(manifest, FolderText(game.folder), game.folder); !text.empty()) {
                manifest = std::move(text);
                if (const auto read = ParseRecompManifest(manifest, nullptr); read && !InputsReadAtStart(*read).empty())
                    yyjson_mut_obj_add_bool(changed.get(), root, "reads_copy", true); // so one from another computer is kept
            } else {
                yyjson_mut_obj_remove_key(root, "guided");
            }
            profile = Written(changed.get());
        };
        if (std::string error; !packs.Read(dir_, game.id, &error, guide)) log::Warning("own games: {}", error);
    }
}

} // namespace infinity::core::games
