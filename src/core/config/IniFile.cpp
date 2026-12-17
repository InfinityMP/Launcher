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

} // namespace

std::string IniFile::NormalizeKey(std::string_view key) const {
    std::string k = Lower(Trim(key));
    if (!prefix_.empty() && k.starts_with(prefix_)) k.erase(0, prefix_.size());
    return k;
}

IniFile IniFile::Parse(std::string_view text, std::string key_prefix) {
    IniFile ini;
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

std::optional<IniFile> IniFile::Load(const std::filesystem::path &file, std::string key_prefix) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return Parse({}, std::move(key_prefix));
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    if (in.bad()) return std::nullopt;
    return Parse(text.str(), std::move(key_prefix));
}

std::optional<std::string> IniFile::Get(std::string_view key) const {
    const std::string k = NormalizeKey(key);
    for (auto it = lines_.rbegin(); it != lines_.rend(); ++it) {
        if (it->key != k) continue;
        const auto eq = it->text.find('=');
        return std::string(Trim(std::string_view(it->text).substr(eq + 1)));
    }
    return std::nullopt;
}

std::map<std::string, std::string> IniFile::All() const {
    std::map<std::string, std::string> out;
    for (const Line &line : lines_) {
        if (line.key.empty()) continue;
        const auto eq = line.text.find('=');
        std::string name(Trim(std::string_view(line.text).substr(0, eq)));
        if (!prefix_.empty() && Lower(name).starts_with(prefix_)) name.erase(0, prefix_.size());
        out[name] = std::string(Trim(std::string_view(line.text).substr(eq + 1)));
    }
    return out;
}

void IniFile::Set(std::string_view key, std::string_view value, std::string_view section) {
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
        line.text = line.text.substr(0, eq + 1) + (spaced ? " " : "") + std::string(value);
        for (int i = last - 1; i >= 0; --i)
            if (lines_[static_cast<size_t>(i)].key == k) lines_.erase(lines_.begin() + i), --last;
        return;
    }

    Line line;
    line.text = std::string(Trim(key)) + " = " + std::string(value);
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
