#pragma once

#include <cstdint>
#include <string>

#include "core/i18n/TextCatalog.h"
#include "core/identity/QrCode.h"
#include "core/identity/SignIn.h"
#include "core/online/Endpoints.h"
#include "ui/nav/Navigator.h"
#include "ui/pages/welcome/WelcomeStep.h"

namespace infinity::ui {

// Sign in with Discord, which the Infinity network needs to play online: the button, then the code and a QR code of
// the sign-in page, then a new Discord account's gamertag. Under the button, where the player signs in ("Signing in
// with id.infinitymp.dev · Change"): another Identity Provider restarts the launcher there.
class DiscordStep final : public IWelcomeStep {
  public:
    DiscordStep(core::identity::ISignIn &signin, IAppControl &app, core::online::IEndpoints &endpoints, const core::i18n::ITextCatalog &text)
        : signin_(signin), app_(app), endpoints_(endpoints), text_(text) {}

    // Every frame, whichever step is shown: follows the sign-in (the browser opened once per code). true once signed in.
    bool Poll();

    std::string Name() const override { return "Discord"; }
    float Frame(kit::Ui &ui, float x0, float y, float x1, float view_h) override;
    std::string NextLabel() const override { return {}; }
    bool Busy() const override;
    void Cancel() override { signin_.Cancel(); }

  private:
    using Snapshot = core::identity::SignInSnapshot;

    float Start(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1);
    float Wait(kit::Ui &ui, std::string_view label, float cx, float y);
    float Code(kit::Ui &ui, const Snapshot &s, float cx, float y);
    float Choose(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1);
    float Provider(kit::Ui &ui, float cx, float y);
    void DrawQr(kit::Ui &ui, float x, float y, float size);
    float ErrorLine(kit::Ui &ui, const Snapshot &s, float cx, float y, float max);
    std::string ErrorText(const Snapshot &s) const;
    std::string T(std::string_view key) const { return std::string(text_.Get(key)); }

    core::identity::ISignIn &signin_;
    IAppControl &app_;
    core::online::IEndpoints &endpoints_;
    const core::i18n::ITextCatalog &text_;

    std::string pending_identity_; // the one the restart's question is about
    std::string opened_url_;       // the page opened in the browser for this code (once)
    std::string qr_url_;
    core::identity::QrCode qr_;
    std::string gamertag_;         // what the player typed for Choosing
    uint64_t seen_revision_ = 0;
};

} // namespace infinity::ui
