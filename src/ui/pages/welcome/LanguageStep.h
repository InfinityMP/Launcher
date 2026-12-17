#pragma once

#include "core/i18n/TextCatalog.h"
#include "ui/nav/Languages.h"
#include "ui/pages/welcome/WelcomeStep.h"

namespace infinity::ui {

// Choose your language: the computer's across the column, then each language in its own script, a card each. A card
// switches the launcher at once (this step's own words with it), through the same choice as Settings.
class LanguageStep final : public IWelcomeStep {
  public:
    LanguageStep(ILanguages &languages, const core::i18n::ITextCatalog &text) : languages_(languages), text_(text) {}

    std::string Name() const override;
    float Frame(kit::Ui &ui, float x0, float y, float x1, float view_h) override;
    std::string NextLabel() const override;

  private:
    // A language's card: its name, ticked while chosen. code "": the computer's.
    void Card(kit::Ui &ui, const std::string &code, const std::string &name, const char *icon, const kit::Rect &r);

    ILanguages &languages_;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
