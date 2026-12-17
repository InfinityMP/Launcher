#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <optional>

#include "app/CommandLine.h"
#include "core/games/GameService.h"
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
#include "ui/pages/GamePages.h"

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
    void PickFolder(const std::string &id, const std::string &title) override;
    void PickFile(const std::string &id, const std::string &title, const std::string &extensions) override;
    std::optional<std::string> TakePicked(const std::string &id) override;

  private:
    void RegisterPages();
    void HandleEvents();
    std::string_view FirstPage() const;

    Options options_;
    std::shared_ptr<const core::i18n::ITextCatalog> text_;
    std::unique_ptr<core::identity::IIdentityApi> identity_;
    std::unique_ptr<core::identity::IAccountStore> accounts_;
    std::unique_ptr<core::identity::SignInService> signin_;
    // the games: the built-in catalog, the player's library, the machine, and what sets up and starts them
    std::unique_ptr<core::games::IGameCatalog> catalog_;
    std::unique_ptr<core::games::ILibraryStore> library_store_;
    std::unique_ptr<core::games::GameLibrary> library_;
    std::unique_ptr<core::system::ISystemProbe> probe_;
    std::unique_ptr<core::system::IDownloader> downloader_;
    std::unique_ptr<core::system::IProcessLauncher> processes_;
    std::unique_ptr<core::games::IGameService> games_;
    ui::GameSelection selection_;
    ui::SdlHost host_;
    std::unique_ptr<ui::IGameArt> art_; // textures: made once the window is open, gone before it closes
    std::unique_ptr<ui::SdlInput> input_;
    kit::Ui ui_;
    ui::PageRegistry pages_;
    ui::PageStack stack_{pages_};
    bool quit_ = false;

    // the pickers' answers, which SDL may give on another thread
    struct Picking {
        Application *app;
        std::string id;
        std::string filter_name, filter_pattern; // kept alive while the dialog is open
        SDL_DialogFileFilter filter;
    };
    static void OnPicked(void *userdata, const char *const *files, int filter);
    std::mutex picked_mutex_;
    std::map<std::string, std::optional<std::string>> picked_; // id -> answer (nullopt: still open)
};

} // namespace infinity::app
