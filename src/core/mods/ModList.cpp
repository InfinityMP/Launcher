#include "core/mods/ModList.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/config/IniFile.h"
#include "core/games/Placeholders.h"
#include "core/platform/Paths.h"

namespace infinity::core::mods {

namespace fs = std::filesystem;
using config::IniFile;

namespace {

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool Contains(const std::vector<std::string> &names, const std::string &name) {
    return std::find(names.begin(), names.end(), name) != names.end();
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

    // Atomically: a temporary file, then a rename.
    bool Write(const fs::path &file) const {
        std::string text;
        for (const std::string &l : lines) text += l + (crlf ? "\r\n" : "\n");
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

std::unique_ptr<IModList> MakeModList(const games::ModListFile &spec, const fs::path &file) {
    if (file.empty()) return nullptr;
    switch (spec.style) {
    case games::ModListStyle::Lines: return std::make_unique<LinesList>(file);
    case games::ModListStyle::PerMod: return std::make_unique<PerModList>(file);
    case games::ModListStyle::Value: return std::make_unique<ValueList>(spec, file);
    }
    return nullptr;
}

fs::path ModListPath(const games::InstallFacts &facts) {
    if (!facts.game || !facts.game->infinity.mods || facts.game->infinity.mods->list.file.empty()) return {};
    games::Placeholders places = facts.Places();
    places.Set("mods", platform::ToUtf8(facts.ModsDir()));
    return places.Path(facts.game->infinity.mods->list.file);
}

} // namespace infinity::core::mods
