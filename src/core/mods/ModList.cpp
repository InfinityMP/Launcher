#include "core/mods/ModList.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

#include <yyjson.h>

#include "core/config/IniFile.h"
#include "core/games/Placeholders.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"

namespace infinity::core::mods {

namespace fs = std::filesystem;
using config::IniFile;
namespace log = core::log;

namespace {

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool Contains(const std::vector<std::string> &names, const std::string &name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

// Atomically: a temporary file, then a rename.
bool WriteWhole(const fs::path &file, const std::string &text) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path temp = file;
    temp += ".infinity-new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out || !(out << text) || !out.flush()) return false;
    }
    fs::rename(temp, file, ec);
    if (!ec) return true;
    std::error_code ignored;
    fs::remove(temp, ignored);
    return false;
}

// A text file as its lines (line ends dropped), written back with the line ends it had.
struct TextLines {
    std::vector<std::string> lines;
    bool existed = false;
    bool crlf = false;

    static TextLines Read(const fs::path &file) {
        TextLines t;
        std::error_code ec;
        if (!fs::is_regular_file(file, ec)) return t;
        std::ifstream in(file, std::ios::binary);
        std::ostringstream s;
        s << in.rdbuf();
        const std::string text = s.str();
        t.existed = true;
        t.crlf = text.find("\r\n") != std::string::npos;
        for (size_t at = 0; at < text.size();) {
            size_t nl = text.find('\n', at);
            if (nl == std::string::npos) nl = text.size();
            std::string line = text.substr(at, nl - at);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            t.lines.push_back(std::move(line));
            at = nl + 1;
        }
        return t;
    }

    bool Write(const fs::path &file) const {
        std::string text;
        for (const std::string &l : lines) text += l + (crlf ? "\r\n" : "\n");
        return WriteWhole(file, text);
    }

    // The first line naming the folder becomes `line` (any other naming it goes); none: it is added at the end.
    template <class NameOf> void Put(const std::string &folder, const std::string &line, NameOf name_of) {
        bool found = false;
        for (auto it = lines.begin(); it != lines.end();) {
            if (name_of(*it) != folder) {
                ++it;
            } else if (found) {
                it = lines.erase(it);
            } else {
                *it++ = line;
                found = true;
            }
        }
        if (!found) lines.push_back(line);
    }
};

// load_order.txt (Metroid Dread): a folder per line, the first loaded first; '#' a comment, "-folder" off. A folder
// not there is off; with no file every folder loads.
class LinesList final : public IModList {
  public:
    explicit LinesList(fs::path file) : file_(std::move(file)) {}

    std::optional<std::vector<std::string>> Enabled() const override {
        const TextLines t = TextLines::Read(file_);
        if (!t.existed) return std::nullopt;
        std::vector<std::string> out;
        for (const std::string &l : t.lines) {
            const std::string_view s = Trim(l);
            if (!s.empty() && s.front() != '#' && s.front() != '-' && !Contains(out, std::string(s))) out.emplace_back(s);
        }
        return out;
    }

    bool SetMany(const std::vector<std::string> &folders, bool on, const std::vector<std::string> &installed) const override {
        TextLines t = TextLines::Read(file_);
        if (!t.existed && on) return true; // every folder loads already
        if (!t.existed) t.lines = installed; // every folder loaded: listed as they loaded
        for (const std::string &folder : folders) t.Put(folder, (on ? "" : "-") + folder, NameOf);
        return t.Write(file_);
    }

    bool Forget(const std::string &folder) const override {
        TextLines t = TextLines::Read(file_);
        const size_t before = t.lines.size();
        std::erase_if(t.lines, [&](const std::string &l) { return NameOf(l) == folder; });
        return t.lines.size() == before || t.Write(file_);
    }

  private:
    // The folder a line names, on or off ("" a comment or a blank line).
    static std::string NameOf(const std::string &line) {
        std::string_view s = Trim(line);
        if (s.empty() || s.front() == '#') return {};
        if (s.front() == '-') s = Trim(s.substr(1));
        return std::string(s);
    }

    fs::path file_;
};

// mods.ini (MK8-online): a line per mod in load order, "folder=1" on and "folder=0" off; a mod not there is off.
class PerModList final : public IModList {
  public:
    explicit PerModList(fs::path file) : file_(std::move(file)) {}

    std::optional<std::vector<std::string>> Enabled() const override {
        std::vector<std::string> out;
        for (const std::string &l : TextLines::Read(file_).lines) {
            const auto [name, value] = Split(l);
            if (!name.empty() && On(value) && !Contains(out, name)) out.push_back(name);
        }
        return out;
    }

    bool SetMany(const std::vector<std::string> &folders, bool on, const std::vector<std::string> &) const override {
        TextLines t = TextLines::Read(file_);
        for (const std::string &folder : folders) t.Put(folder, folder + (on ? "=1" : "=0"), [](const std::string &l) { return Split(l).first; });
        return t.Write(file_);
    }

    bool Forget(const std::string &folder) const override {
        TextLines t = TextLines::Read(file_);
        const size_t before = t.lines.size();
        std::erase_if(t.lines, [&](const std::string &l) { return Split(l).first == folder; });
        return t.lines.size() == before || t.Write(file_);
    }

  private:
    // A line's folder and value ({} for a comment, a section or a blank line).
    static std::pair<std::string, std::string> Split(const std::string &line) {
        const std::string_view s = Trim(line);
        const size_t eq = s.find('=');
        if (s.empty() || s.front() == '#' || s.front() == ';' || s.front() == '[' || eq == std::string_view::npos) return {};
        return {std::string(Trim(s.substr(0, eq))), std::string(Trim(s.substr(eq + 1)))};
    }

    static bool On(std::string value) {
        for (char &c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return value == "1" || value == "true" || value == "yes" || value == "on";
    }

    fs::path file_;
};

// A key's comma-separated value, in an ini or a flat TOML file (mkw-recomp's "mods = a, b", GoldenEye's
// mods = "a,b"). The key keeps its spelling and place; the rest of the file stays as it was.
class ValueList final : public IModList {
  public:
    ValueList(games::ModListFile spec, fs::path file) : spec_(std::move(spec)), file_(std::move(file)) {}

    std::optional<std::vector<std::string>> Enabled() const override {
        const auto ini = Load();
        std::string value = ini ? ini->Get(spec_.key).value_or("") : std::string();
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
        if (!spec_.none.empty() && value == spec_.none) return std::vector<std::string>{};
        std::vector<std::string> names = SplitModList(value);
        if (names.empty() && spec_.empty_loads_all) return std::nullopt;
        return names;
    }

    bool SetMany(const std::vector<std::string> &folders, bool on, const std::vector<std::string> &installed) const override {
        const auto enabled = Enabled();
        if (!enabled && on) return true; // every folder loads already
        std::vector<std::string> names = enabled.value_or(installed);
        for (const std::string &folder : folders) {
            if (!on) std::erase(names, folder);
            else if (!Contains(names, folder)) names.push_back(folder); // the last one wins a file two mods change, as the recomps read the list
        }
        return Write(names);
    }

    bool Forget(const std::string &folder) const override {
        auto names = Enabled();
        if (!names || !Contains(*names, folder)) return true;
        std::erase(*names, folder);
        return Write(*names);
    }

  private:
    std::optional<IniFile> Load() const { return IniFile::Load(file_, {}, spec_.toml ? IniFile::Syntax::Toml : IniFile::Syntax::Ini); }

    // An empty list says `none`, or leaves the key out.
    bool Write(const std::vector<std::string> &names) const {
        auto ini = Load();
        if (!ini) return false;
        const std::string before = ini->Text();
        std::string joined;
        for (const std::string &n : names) joined += (joined.empty() ? "" : ",") + n;
        if (names.empty() && spec_.none.empty()) ini->Remove(spec_.key);
        else ini->Set(spec_.key, names.empty() ? spec_.none : joined, spec_.section, true);
        return ini->Text() == before || ini->Save(file_);
    }

    games::ModListFile spec_;
    fs::path file_;
};

// What of an origin a list may keep, by info.json's names.
constexpr std::pair<const char *, std::string ModOrigin::*> kOriginTexts[] = {
    {"name", &ModOrigin::name}, {"author", &ModOrigin::author},       {"version", &ModOrigin::version},    {"category", &ModOrigin::category},
    {"license", &ModOrigin::license}, {"url", &ModOrigin::url}, {"file_name", &ModOrigin::file_name}, {"thumb_url", &ModOrigin::thumb_url}};
constexpr std::pair<const char *, int ModOrigin::*> kOriginNumbers[] = {{"id", &ModOrigin::id}, {"file_id", &ModOrigin::file_id}};

// A JSON file the recomp and its tools write too: an object with an entry for each mod under its folder's name, and maybe the
// order they load in. Every key it does not know stays, and so does the order of all of them.
class JsonList final : public IModList {
  public:
    JsonList(games::ModListFile spec, fs::path file, fs::path copy) : spec_(std::move(spec)), file_(std::move(file)), copy_(std::move(copy)) {}

    std::optional<std::vector<std::string>> Enabled() const override {
        std::vector<std::string> out;
        const Document doc = Load();
        yyjson_mut_val *mods = Mods(doc.get());
        const auto on = [&](const std::string &folder) { return yyjson_mut_get_bool(yyjson_mut_obj_getn(Find(mods, folder), spec_.enabled.data(), spec_.enabled.size())); };
        size_t i, n;
        yyjson_mut_val *key, *item;
        yyjson_mut_arr_foreach(Order(doc.get()), i, n, item) if (const std::string folder = Text(item); on(folder) && !Contains(out, folder)) out.push_back(folder);
        yyjson_mut_obj_foreach(mods, i, n, key, item) if (const std::string folder = Text(key); on(folder) && !Contains(out, folder)) out.push_back(folder);
        return out;
    }

    bool SetMany(const std::vector<std::string> &folders, bool on, const std::vector<std::string> &installed) const override {
        const Document doc = Load();
        if (!doc) return false;
        for (const std::string &folder : folders) {
            yyjson_mut_val *entry = Find(Mods(doc.get(), true), folder);
            if (!yyjson_mut_is_obj(entry)) entry = Fresh(doc.get(), folder);
            Put(doc.get(), entry, spec_.enabled, yyjson_mut_bool(doc.get(), on));
            if (on) Place(doc.get(), folder, installed);
        }
        return Write(doc.get());
    }

    bool Forget(const std::string &folder) const override {
        std::error_code ec;
        if (!fs::exists(file_, ec)) return true;
        const Document doc = Load();
        if (!doc) return false;
        yyjson_mut_obj_remove_strn(Mods(doc.get()), folder.data(), folder.size());
        yyjson_mut_val *order = Order(doc.get());
        for (size_t i = yyjson_mut_arr_size(order); i-- > 0;)
            if (Text(yyjson_mut_arr_get(order, i)) == folder) yyjson_mut_arr_remove(order, i);
        return Write(doc.get());
    }

    bool Add(const std::string &folder, const ModOrigin *origin, const std::vector<std::string> &installed) const override {
        const Document doc = Load();
        if (!doc) return false;
        yyjson_mut_doc *d = doc.get();
        yyjson_mut_val *entry = Fresh(d, folder);
        Put(d, entry, spec_.enabled, yyjson_mut_bool(d, true));
        for (const auto &[name, at] : kOriginTexts)
            if (const std::string key = KeyOf(name); origin && !key.empty() && !(origin->*at).empty()) Put(d, entry, key, String(d, origin->*at));
        for (const auto &[name, at] : kOriginNumbers)
            if (const std::string key = KeyOf(name); origin && !key.empty() && origin->*at > 0) Put(d, entry, key, yyjson_mut_int(d, origin->*at));
        Place(d, folder, installed);
        return Write(d);
    }

    bool KeepsOrigins() const override { return !spec_.origin.empty(); }

    std::map<std::string, ModOrigin> Origins() const override {
        std::map<std::string, ModOrigin> out;
        if (!KeepsOrigins()) return out;
        const Document doc = Load();
        size_t i, n;
        yyjson_mut_val *folder, *entry;
        yyjson_mut_obj_foreach(Mods(doc.get()), i, n, folder, entry) {
            ModOrigin o;
            for (const auto &[name, at] : kOriginTexts)
                if (const std::string key = KeyOf(name); !key.empty()) o.*at = Text(yyjson_mut_obj_getn(entry, key.data(), key.size()));
            for (const auto &[name, at] : kOriginNumbers)
                if (const std::string key = KeyOf(name); !key.empty())
                    if (yyjson_mut_val *v = yyjson_mut_obj_getn(entry, key.data(), key.size()); yyjson_mut_is_int(v)) o.*at = static_cast<int>(yyjson_mut_get_sint(v));
            if (o.url.empty() && o.id > 0) o.url = "https://gamebanana.com/mods/" + std::to_string(o.id);
            out[Text(folder)] = std::move(o);
        }
        return out;
    }

  private:
    struct Free {
        void operator()(yyjson_mut_doc *d) const { yyjson_mut_doc_free(d); }
    };
    using Document = std::unique_ptr<yyjson_mut_doc, Free>;

    static std::string Text(yyjson_mut_val *v) { return yyjson_mut_is_str(v) ? std::string(yyjson_mut_get_str(v), yyjson_mut_get_len(v)) : std::string(); }
    static yyjson_mut_val *String(yyjson_mut_doc *d, const std::string &text) { return yyjson_mut_strncpy(d, text.data(), text.size()); }
    static void Put(yyjson_mut_doc *d, yyjson_mut_val *object, const std::string &key, yyjson_mut_val *value) { yyjson_mut_obj_put(object, String(d, key), value); }
    static yyjson_mut_val *Find(yyjson_mut_val *object, const std::string &key) { return yyjson_mut_obj_getn(object, key.data(), key.size()); }
    std::string KeyOf(const char *name) const {
        const auto it = spec_.origin.find(name);
        return it == spec_.origin.end() ? std::string() : it->second;
    }

    // A file's object; null when there is none in it. there: whether there is a file.
    static Document Parse(const fs::path &file, bool *there) {
        std::error_code ec;
        *there = !file.empty() && fs::exists(file, ec);
        if (!*there) return nullptr;
        std::ifstream in(file, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        yyjson_doc *read = yyjson_read(text.data(), text.size(), 0); // as strictly as the recomp's own tools
        Document doc(yyjson_is_obj(yyjson_doc_get_root(read)) ? yyjson_doc_mut_copy(read, nullptr) : nullptr);
        yyjson_doc_free(read);
        return doc;
    }

    // The list, or its copy when it is damaged, as the recomp does; an empty one when there is neither. Null: damaged, and written over
    // it would take the player's other mods with it.
    Document Load() const {
        bool there = false, copied = false;
        if (Document doc = Parse(file_, &there)) return doc;
        if (Document doc = Parse(copy_, &copied)) return doc;
        if (there || copied) {
            log::Warning("mods: {} cannot be read", platform::ToUtf8(file_));
            return nullptr;
        }
        Document doc(yyjson_mut_doc_new(nullptr));
        yyjson_mut_doc_set_root(doc.get(), yyjson_mut_obj(doc.get()));
        return doc;
    }

    yyjson_mut_val *Mods(yyjson_mut_doc *d, bool make = false) const {
        yyjson_mut_val *root = yyjson_mut_doc_get_root(d), *mods = Find(root, spec_.key);
        if (yyjson_mut_is_obj(mods)) return mods;
        if (!make) return nullptr;
        Put(d, root, spec_.key, mods = yyjson_mut_obj(d));
        return mods;
    }

    yyjson_mut_val *Order(yyjson_mut_doc *d) const {
        yyjson_mut_val *order = spec_.order.empty() ? nullptr : Find(yyjson_mut_doc_get_root(d), spec_.order);
        return yyjson_mut_is_arr(order) ? order : nullptr;
    }

    // An empty entry for the folder, in the place of one there.
    yyjson_mut_val *Fresh(yyjson_mut_doc *d, const std::string &folder) const {
        yyjson_mut_val *entry = yyjson_mut_obj(d);
        Put(d, Mods(d, true), folder, entry);
        return entry;
    }

    // In the order: where it is, else last, after those the order does not have yet (the recomp loads them after the others).
    void Place(yyjson_mut_doc *d, const std::string &folder, const std::vector<std::string> &installed) const {
        if (spec_.order.empty()) return;
        yyjson_mut_val *order = Order(d), *item;
        if (!order) Put(d, yyjson_mut_doc_get_root(d), spec_.order, order = yyjson_mut_arr(d));
        std::vector<std::string> names;
        size_t i, n;
        yyjson_mut_arr_foreach(order, i, n, item) names.push_back(Text(item));
        if (Contains(names, folder)) return;
        for (const std::string &other : installed)
            if (other != folder && !Contains(names, other)) yyjson_mut_arr_append(order, String(d, other));
        yyjson_mut_arr_append(order, String(d, folder));
    }

    bool Write(yyjson_mut_doc *d) const {
        size_t len = 0;
        char *out = yyjson_mut_write(d, YYJSON_WRITE_PRETTY_TWO_SPACES, &len);
        if (!out) return false;
        const std::string text = std::string(out, len) + "\n";
        free(out);
        if (!WriteWhole(file_, text)) return false;
        if (!copy_.empty() && !WriteWhole(copy_, text)) log::Warning("mods: {} was not written", platform::ToUtf8(copy_));
        return true;
    }

    games::ModListFile spec_;
    fs::path file_, copy_;
};

} // namespace

std::vector<std::string> SplitModList(std::string_view text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(',', start);
        if (end == std::string_view::npos) end = text.size();
        const std::string name(Trim(text.substr(start, end - start)));
        if (!name.empty() && !Contains(out, name)) out.push_back(name);
        start = end + 1;
    }
    return out;
}

std::unique_ptr<IModList> MakeModList(const games::ModListFile &spec, const fs::path &file, const fs::path &copy) {
    if (file.empty()) return nullptr;
    switch (spec.style) {
    case games::ModListStyle::Lines: return std::make_unique<LinesList>(file);
    case games::ModListStyle::PerMod: return std::make_unique<PerModList>(file);
    case games::ModListStyle::Value: return std::make_unique<ValueList>(spec, file);
    case games::ModListStyle::Json: return std::make_unique<JsonList>(spec, file, copy);
    }
    return nullptr;
}

fs::path ModsPlace(const games::InstallFacts &facts, const std::string &place) {
    if (place.empty()) return {};
    games::Placeholders places = facts.Places();
    places.Set("mods", platform::ToUtf8(facts.ModsDir()));
    return places.Path(place);
}

fs::path ModListPath(const games::InstallFacts &facts) {
    return facts.game && facts.game->infinity.mods ? ModsPlace(facts, facts.game->infinity.mods->list.file) : fs::path();
}

} // namespace infinity::core::mods
