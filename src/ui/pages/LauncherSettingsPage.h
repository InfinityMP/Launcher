#pragma once

#include <string_view>

#include "core/i18n/TextCatalog.h"
#include "core/online/Endpoints.h"
#include "ui/nav/InterfaceSize.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Languages.h"
#include "ui/nav/Page.h"

namespace infinity::ui {

// The launcher's own settings (the dock's Settings): its language (the computer's or one the player picks) and its
// size (a handheld's or smaller, for a desktop's screen); under Advanced, the services it talks to (the Identity
// Provider, which takes a restart, and the Beholder), a community one marked as such.
class LauncherSettingsPage final : public IPage {
  public:
    static constexpr std::string_view kId = "settings";

    LauncherSettingsPage(ILanguages &languages, IInterfaceSize &size, core::online::IEndpoints &endpoints, IAppControl &app,
                         const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;

  private:
    ILanguages &languages_;
    IInterfaceSize &size_;
    core::online::IEndpoints &endpoints_;
    IAppControl &app_;
    std::string identity_, beholder_; // the fields: what is in use, or what was typed
    std::string pending_identity_;    // the one the restart's question is about

    float Advanced(kit::Ui &ui, float x0, float y, float x1);
    void Invalid(kit::Ui &ui) const;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
