#pragma once

#include <memory>

#include "app/CommandLine.h"
#include "core/i18n/TextCatalog.h"
#include "core/identity/AccountStore.h"
#include "core/identity/IdentityApi.h"
#include "core/identity/SignInService.h"
#include "ui/host/SdlHost.h"
#include "ui/host/SdlInput.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/PageRegistry.h"
#include "ui/nav/PageStack.h"

namespace infinity::app {

// The composition root: builds the services, registers the pages, opens the window and runs the frame loop.
class Application final : public ui::IAppControl {
  public:
    explicit Application(Options options);
    // The process's exit code.
    int Run();

    // ui::IAppControl
    void RequestQuit() override { quit_ = true; }
    void ToggleFullscreen() override;
    bool IsFullscreen() const override;
    bool OpenUrl(const std::string &url) override;

  private:
    void RegisterPages();
    void HandleEvents();
    std::string_view FirstPage() const;

    Options options_;
    std::shared_ptr<const core::i18n::ITextCatalog> text_;
    std::unique_ptr<core::identity::IIdentityApi> identity_;
    std::unique_ptr<core::identity::IAccountStore> accounts_;
    std::unique_ptr<core::identity::SignInService> signin_;
    ui::SdlHost host_;
    std::unique_ptr<ui::SdlInput> input_;
    kit::Ui ui_;
    ui::PageRegistry pages_;
    ui::PageStack stack_{pages_};
    bool quit_ = false;
};

} // namespace infinity::app
