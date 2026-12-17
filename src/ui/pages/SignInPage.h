#pragma once

#include <cstdint>
#include <string>

#include "core/i18n/TextCatalog.h"
#include "core/identity/QrCode.h"
#include "core/identity/SignIn.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "core/online/Endpoints.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// The welcome page, and the first one the launcher opens: Sign in with Discord, which the Infinity network needs to
// play online. Shows the code and a QR code of the sign-in page, lets a new Discord account pick its gamertag, and
// goes to Home once signed in.
class SignInPage final : public IPage {
  public:
    static constexpr std::string_view kId = "signin";

    SignInPage(core::identity::ISignIn &signin, INavigator &navigator, IAppControl &app, IBrandArt &brand, core::online::IEndpoints &endpoints,
               const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;
    bool OnBack() override;

  private:
    using Snapshot = core::identity::SignInSnapshot;

    void Welcome(kit::Ui &ui, float x0, float x1);
    // Where the player signs in ("Using id.anarqz.dev · Change"): another Identity Provider restarts the launcher there.
    void Provider(kit::Ui &ui, float x0, float y);
    void Card(kit::Ui &ui, const Snapshot &s, float x0, float y0, float x1, float y1);
    void Start(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1);
    void Busy(kit::Ui &ui, std::string_view label, float x0, float y, float x1);
    void Code(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1);
    void Choose(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1);
    void DrawQr(kit::Ui &ui, float x, float y, float size);
    float ErrorLine(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1);
    std::string ErrorText(const Snapshot &s) const;
    std::string T(std::string_view key) const { return std::string(text_.Get(key)); }

    core::identity::ISignIn &signin_;
    INavigator &navigator_;
    IAppControl &app_;
    IBrandArt &brand_;
    core::online::IEndpoints &endpoints_;
    std::string pending_identity_; // the one the restart's question is about
    const core::i18n::ITextCatalog &text_;

    std::string opened_url_;          // the page opened in the browser for this code (once)
    std::string qr_url_;
    core::identity::QrCode qr_;
    std::string gamertag_;            // what the player typed for Choosing
    uint64_t seen_revision_ = 0;
    bool left_ = false;
};

} // namespace infinity::ui
