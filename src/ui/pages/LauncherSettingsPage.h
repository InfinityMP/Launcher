#pragma once

#include <string_view>

#include "core/i18n/TextCatalog.h"
#include "ui/nav/Languages.h"
#include "ui/nav/Page.h"

namespace infinity::ui {

// The launcher's own settings (the dock's Settings): its language, the computer's or one the player picks.
class LauncherSettingsPage final : public IPage {
  public:
    static constexpr std::string_view kId = "settings";

    LauncherSettingsPage(ILanguages &languages, const core::i18n::ITextCatalog &text) : languages_(languages), text_(text) {}

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;

  private:
    ILanguages &languages_;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
