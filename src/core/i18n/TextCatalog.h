#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace infinity::core::i18n {

// The launcher's words by key ("home.add_game"). Pages depend on this interface only, never on where the texts come
// from.
class ITextCatalog {
  public:
    virtual ~ITextCatalog() = default;
    // The text for a key, or nothing when this catalog has none.
    virtual std::optional<std::string_view> Find(std::string_view key) const = 0;
    // The text for a key; the key itself when no catalog has it (a missing text shows up, it never hides a button).
    std::string_view Get(std::string_view key) const;
};

// A catalog read from a .lang file: UTF-8 lines "key = value"; '#' starts a comment line; blank lines are ignored;
// "\n" in a value is a line break. The language's name is the file's "language.name".
class LangCatalog final : public ITextCatalog {
  public:
    static LangCatalog Parse(std::string_view text);
    std::optional<std::string_view> Find(std::string_view key) const override;
    std::size_t Size() const { return texts_.size(); }
    // Every text rewritten by fn (a script drawn otherwise than written: Arabic joined, Hindi's syllables).
    template <typename Fn> void Rewrite(Fn fn) {
        for (auto &[key, value] : texts_) value = fn(value);
    }
    // Calls fn(key, value) for every text.
    template <typename Fn> void ForEach(Fn fn) const {
        for (const auto &[key, value] : texts_) fn(key, value);
    }

  private:
    struct Hash {
        using is_transparent = void;
        std::size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
    };
    std::unordered_map<std::string, std::string, Hash, std::equal_to<>> texts_;
};

// A language over its fallback (English): what the first lacks comes from the second.
class FallbackCatalog final : public ITextCatalog {
  public:
    FallbackCatalog(std::shared_ptr<const ITextCatalog> primary, std::shared_ptr<const ITextCatalog> fallback);
    std::optional<std::string_view> Find(std::string_view key) const override;

  private:
    std::shared_ptr<const ITextCatalog> primary_, fallback_;
};

} // namespace infinity::core::i18n
