#pragma once

#include <string>
#include <vector>

namespace infinity::ui {

// The launcher's language, as the Settings page sees it.
struct LanguageOption {
    std::string code; // "pt-BR"
    std::string name; // in its own script, ready to draw ("Português (Brasil)")
};

class ILanguages {
  public:
    virtual ~ILanguages() = default;
    virtual std::vector<LanguageOption> Options() const = 0;
    // The player's choice ("": the computer's language).
    virtual std::string Chosen() const = 0;
    // The language the computer's settings ask for, ready to draw.
    virtual std::string SystemName() const = 0;
    // Switches the launcher at once and keeps the choice ("": follow the computer).
    virtual void Choose(const std::string &code) = 0;
};

} // namespace infinity::ui
