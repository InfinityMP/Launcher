#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "core/i18n/TextCatalog.h"
#include "core/identity/SignIn.h"
#include "core/online/Endpoints.h"
#include "ui/nav/Appearance.h"
#include "ui/nav/FirstRun.h"
#include "ui/nav/InterfaceSize.h"
#include "ui/nav/Languages.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/pages/GamePages.h"
#include "ui/pages/welcome/DiscordStep.h"
#include "ui/pages/welcome/WelcomeFlow.h"

namespace infinity::ui {

// What the welcome's choices go through: the same as the launcher's Settings.
struct WelcomeChoices {
    ILanguages &languages;
    IAppearance &appearance;
    IInterfaceSize &size;
    IFirstRun &first_run;
};

// The first page the launcher opens until the player is signed in: the welcome, a step at a time (Welcome to Infinity,
// the language, the theme and size, then Sign in with Discord, which the Infinity network needs to play online), the
// steps along the top, Back and Continue under them. A first run starts at Welcome; a player who signed out at the
// sign-in, Back still reaching the others. Goes to Home once signed in.
class SignInPage final : public IPage {
  public:
    static constexpr std::string_view kId = "signin";

    SignInPage(core::identity::ISignIn &signin, INavigator &navigator, IAppControl &app, IBrandArt &brand, core::online::IEndpoints &endpoints,
               WelcomeChoices choices, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;
    bool OnBack() override;

  private:
    IWelcomeStep &Current() const { return *steps_[static_cast<size_t>(flow_.Index())]; }
    // The logo and the name, small, at the top left (the first step has them large).
    void Brand(kit::Ui &ui, float cy);
    // The steps along the top: each a disc (ticked once done, the accent for this one) and its name under it.
    void Steps(kit::Ui &ui, float cy);
    // Back and Continue under the step (Continue alone, centred, on the first).
    void Footer(kit::Ui &ui, float x0, float y, float x1);

    INavigator &navigator_;
    IBrandArt &brand_;
    const core::i18n::ITextCatalog &text_;
    WelcomeFlow flow_;
    DiscordStep *discord_ = nullptr; // one of steps_
    std::array<std::unique_ptr<IWelcomeStep>, WelcomeFlow::kSteps> steps_;
    int shown_ = -1;          // the step drawn last
    uint64_t shown_at_ = 0;   // since when: a new one fades in
    bool left_ = false;
};

} // namespace infinity::ui
