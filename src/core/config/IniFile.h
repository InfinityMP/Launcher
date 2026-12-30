#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace infinity::core::config {

// A recomp's settings file ("key = value" lines, '#' or ';' comments, [sections] that only group), edited the way
// the recomp itself does: only the lines of keys that change are touched; comments, blank lines, unknown keys,
// the order, a UTF-8 BOM and CRLF line ends are kept byte for byte. Keys compare without letter case; an optional
// prefix ("MKW_") may be written before a key and still matches.
//
// Toml: a flat TOML file the same way ("key = value", [tables] that only group): values are read without their quotes
// and a trailing comment, and written as TOML (a string quoted, true, false and numbers bare; one that has its quotes, or
// an array, as it is); a value that was a string stays one, and a line's trailing comment is kept.
//
// Word: a file that holds one value and nothing else ("off"): it is the value of any key.
class IniFile {
  public:
    enum class Syntax { Ini, Toml, Word };

    static IniFile Parse(std::string_view text, std::string key_prefix = {}, Syntax syntax = Syntax::Ini);
    // nullopt when the file cannot be read; an absent file is an empty IniFile.
    static std::optional<IniFile> Load(const std::filesystem::path &file, std::string key_prefix = {}, Syntax syntax = Syntax::Ini);

    // The value of key ("" is a value: set to nothing); nullopt when the file does not have it. The later of two
    // lines with the same key wins, as the recomps read it.
    std::optional<std::string> Get(std::string_view key) const;
    std::map<std::string, std::string> All() const; // key (as written, without the prefix) -> value

    // Changes the key's line, or adds "key = value" at the end of its section (section "" = the end of the file;
    // a missing section is added). Ini: a value is written as is. text: a string whatever it looks like (Toml).
    void Set(std::string_view key, std::string_view value, std::string_view section = {}, bool text = false);
    // Removes every line of the key.
    void Remove(std::string_view key);

    std::string Text() const;
    // Writes atomically (a temporary file, then a rename). false on a disk error.
    bool Save(const std::filesystem::path &file) const;

  private:
    struct Line {
        std::string text;      // the line as it was or as written, without its line end
        std::string key;       // lower-case, prefix removed; "" for comments, blanks, sections
        std::string section;   // lower-case name of the section it is in
        bool is_section = false;
    };
    std::string NormalizeKey(std::string_view key) const;
    std::string ValueOf(const Line &line) const;
    std::string Written(std::string_view value, bool text) const;

    std::vector<Line> lines_;
    Syntax syntax_ = Syntax::Ini;
    std::string prefix_;       // lower-case
    bool bom_ = false, crlf_ = false, final_newline_ = true;
};

} // namespace infinity::core::config
