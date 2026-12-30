#include "core/config/IniFile.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

namespace infinity::core::config {

namespace {

std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

// A TOML value, from what follows its '=': a string's content (quotes and escapes undone) or a bare value without its
// comment. end: where the value ends in that text (a trailing comment starts there).
struct TomlValue {
    std::string text;
    bool quoted = false;
    size_t end = 0;
};

TomlValue ReadToml(std::string_view rest) {
    TomlValue out;
    size_t i = 0;
    while (i < rest.size() && (rest[i] == ' ' || rest[i] == '\t')) ++i;
    if (i < rest.size() && (rest[i] == '"' || rest[i] == '\'')) {
        const char quote = rest[i++];
        out.quoted = true;
        for (; i < rest.size() && rest[i] != quote; ++i) {
            if (quote == '"' && rest[i] == '\\' && i + 1 < rest.size()) {
                const char e = rest[++i];
                if (e == 'n') out.text += '\n';
                else if (e == 't') out.text += '\t';
                else if (e == 'r') out.text += '\r';
                else if (e == '"' || e == '\\') out.text += e;
                else out.text += std::string{'\\', e};
                continue;
            }
            out.text += rest[i];
        }
        out.end = std::min(i + 1, rest.size());
        return out;
    }
    const size_t hash = rest.find('#', i);
    out.end = hash == std::string_view::npos ? rest.size() : hash;
    while (out.end > i && (rest[out.end - 1] == ' ' || rest[out.end - 1] == '\t')) --out.end;
    out.text = std::string(rest.substr(i, out.end - i));
    return out;
}

// A TOML integer or float as written bare ("1", "-0.5", "1e3"; no leading zero).
bool TomlNumber(std::string_view v) {
    size_t i = 0;
    if (i < v.size() && (v[i] == '+' || v[i] == '-')) ++i;
    auto digits = [&] {
        const size_t from = i;
        while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
        return i > from;
    };
    const size_t whole = i;
    if (!digits() || (v[whole] == '0' && i - whole > 1)) return false;
    if (i < v.size() && v[i] == '.' && (++i, !digits())) return false;
    if (i < v.size() && (v[i] == 'e' || v[i] == 'E')) {
        ++i;
        if (i < v.size() && (v[i] == '+' || v[i] == '-')) ++i;
        if (!digits()) return false;
    }
    return i == v.size();
}

// A string or an array written as TOML has it already ("\"xenos\"", as a recomplauncher.json gives its values).
bool TomlAsWritten(std::string_view v) {
    if (v.size() < 2) return false;
    if (v.front() == '[') return v.back() == ']';
    if (v.front() != '"' && v.front() != '\'') return false;
    return v.back() == v.front() && ReadToml(v).end == v.size();
}

} // namespace

std::string IniFile::NormalizeKey(std::string_view key) const {
    std::string k = Lower(Trim(key));
    if (!prefix_.empty() && k.starts_with(prefix_)) k.erase(0, prefix_.size());
    return k;
}

std::string IniFile::ValueOf(const Line &line) const {
    const std::string_view rest = std::string_view(line.text).substr(line.text.find('=') + 1);
    return syntax_ == Syntax::Toml ? ReadToml(rest).text : std::string(Trim(rest));
}

std::string IniFile::Written(std::string_view value, bool text) const {
    if (syntax_ == Syntax::Ini || (!text && (TomlAsWritten(value) || value == "true" || value == "false" || TomlNumber(value)))) return std::string(value);
    std::string out = "\"";
    for (const char c : value) {
        if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else {
            if (c == '"' || c == '\\') out += '\\';
            out += c;
        }
    }
    return out + "\"";
}

IniFile IniFile::Parse(std::string_view text, std::string key_prefix, Syntax syntax) {
    IniFile ini;
    ini.syntax_ = syntax;
    ini.prefix_ = Lower(key_prefix);
    if (text.starts_with("\xEF\xBB\xBF")) ini.bom_ = true, text.remove_prefix(3);
    ini.crlf_ = text.find("\r\n") != std::string_view::npos;
    ini.final_newline_ = text.empty() || text.back() == '\n';
    std::string section;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view raw = text.substr(start, end - start);
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        start = end + 1;

        Line line;
        line.text = std::string(raw);
        const std::string_view t = Trim(raw);
        if (t.size() >= 2 && t.front() == '[' && t.back() == ']') {
            section = Lower(Trim(t.substr(1, t.size() - 2)));
            line.is_section = true;
        } else if (!t.empty() && t.front() != '#' && t.front() != ';') {
            if (const auto eq = t.find('='); eq != std::string_view::npos) line.key = ini.NormalizeKey(t.substr(0, eq));
        }
        line.section = section;
        ini.lines_.push_back(std::move(line));
    }
    return ini;
}

std::optional<IniFile> IniFile::Load(const std::filesystem::path &file, std::string key_prefix, Syntax syntax) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return Parse({}, std::move(key_prefix), syntax);
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    if (in.bad()) return std::nullopt;
    return Parse(text.str(), std::move(key_prefix), syntax);
}

std::optional<std::string> IniFile::Get(std::string_view key) const {
    if (syntax_ == Syntax::Word) {
        for (const Line &line : lines_)
            if (const auto word = Trim(line.text); !word.empty()) return std::string(word);
        return std::nullopt;
    }
    const std::string k = NormalizeKey(key);
    for (auto it = lines_.rbegin(); it != lines_.rend(); ++it)
        if (it->key == k) return ValueOf(*it);
    return std::nullopt;
}

std::map<std::string, std::string> IniFile::All() const {
    std::map<std::string, std::string> out;
    for (const Line &line : lines_) {
        if (line.key.empty()) continue;
        const auto eq = line.text.find('=');
        std::string name(Trim(std::string_view(line.text).substr(0, eq)));
        if (!prefix_.empty() && Lower(name).starts_with(prefix_)) name.erase(0, prefix_.size());
        out[name] = ValueOf(line);
    }
    return out;
}

void IniFile::Set(std::string_view key, std::string_view value, std::string_view section, bool text) {
    if (syntax_ == Syntax::Word) {
        lines_.assign(1, {});
        lines_.front().text = std::string(value);
        return;
    }
    const std::string k = NormalizeKey(key);
    // the last line with the key is the one the recomp reads: change it, drop the earlier ones
    int last = -1;
    for (int i = 0; i < static_cast<int>(lines_.size()); ++i)
        if (lines_[static_cast<size_t>(i)].key == k) last = i;
    if (last >= 0) {
        Line &line = lines_[static_cast<size_t>(last)];
        const auto eq = line.text.find('=');
        // keep the key as written and the spacing before '=': "KEY = old" -> "KEY = new"
        const bool spaced = eq + 1 < line.text.size() && line.text[eq + 1] == ' ';
        std::string tail; // TOML: a trailing comment, kept
        if (syntax_ == Syntax::Toml) {
            const std::string_view rest = std::string_view(line.text).substr(eq + 1);
            const TomlValue old = ReadToml(rest);
            tail = std::string(rest.substr(old.end));
            text = text || (old.quoted && !TomlAsWritten(value));
        }
        line.text = line.text.substr(0, eq + 1) + (spaced ? " " : "") + Written(value, text) + tail;
        for (int i = last - 1; i >= 0; --i)
            if (lines_[static_cast<size_t>(i)].key == k) lines_.erase(lines_.begin() + i), --last;
        return;
    }

    Line line;
    line.text = std::string(Trim(key)) + " = " + Written(value, text);
    line.key = k;
    line.section = Lower(section);
    if (section.empty()) {
        // before the first section, or at the end when there is none
        auto first_section = std::find_if(lines_.begin(), lines_.end(), [](const Line &l) { return l.is_section; });
        if (first_section == lines_.end()) {
            lines_.push_back(std::move(line));
            return;
        }
        while (first_section != lines_.begin() && Trim((first_section - 1)->text).empty()) --first_section;
        lines_.insert(first_section, std::move(line));
        return;
    }
    // at the end of the section's own lines (before the blank lines ending it); a new section at the end
    int end = -1;
    for (int i = 0; i < static_cast<int>(lines_.size()); ++i)
        if (lines_[static_cast<size_t>(i)].section == line.section) end = i;
    if (end < 0) {
        Line header;
        header.text = "[" + std::string(Trim(section)) + "]";
        header.is_section = true;
        header.section = line.section;
        if (!lines_.empty() && !Trim(lines_.back().text).empty()) lines_.push_back({});
        lines_.push_back(std::move(header));
        lines_.push_back(std::move(line));
        return;
    }
    while (end > 0 && Trim(lines_[static_cast<size_t>(end)].text).empty() && !lines_[static_cast<size_t>(end)].is_section) --end;
    lines_.insert(lines_.begin() + end + 1, std::move(line));
}

void IniFile::Remove(std::string_view key) {
    if (syntax_ == Syntax::Word) lines_.clear();
    const std::string k = NormalizeKey(key);
    std::erase_if(lines_, [&](const Line &l) { return l.key == k; });
}

std::string IniFile::Text() const {
    std::string out;
    if (bom_) out += "\xEF\xBB\xBF";
    const char *eol = crlf_ ? "\r\n" : "\n";
    for (size_t i = 0; i < lines_.size(); ++i) {
        out += lines_[i].text;
        if (i + 1 < lines_.size() || final_newline_) out += eol;
    }
    return out;
}

bool IniFile::Save(const std::filesystem::path &file) const {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        const std::string text = Text();
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out.flush()) return false;
    }
    std::filesystem::rename(temp, file, ec);
    if (ec) std::filesystem::remove(temp, ec);
    return !ec;
}

} // namespace infinity::core::config
