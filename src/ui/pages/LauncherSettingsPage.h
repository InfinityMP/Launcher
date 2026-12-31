#pragma once

#include <string_view>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/DiscordStatus.h"
#include "core/online/Endpoints.h"
#include "core/online/LobbyAlerts.h"
#include "core/update/SelfUpdate.h"
#include "ui/nav/Appearance.h"
#include "ui/nav/Background.h"
#include "ui/nav/DataFolder.h"
#include "ui/nav/InterfaceSize.h"
#include "ui/nav/Languages.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"

namespace infinity::ui {

// The launcher's own settings (the dock's Settings), a category per page beside them: General (the language: the
// computer's or one the player picks; what closing the window does; whether it starts with the system; the status on Discord), Notifications (the lobbies that open), Appearance (light or dark, and the size: a handheld's or smaller), Online
// services (the Identity Provider, which takes a restart, and the Beholder; a community one marked as such), Data (the
// launcher's data folder, opened, or moved beside the launcher or to the user's folder; the library's folder, opened, or
// moved with its games to another, as Steam moves a library) and About (the version, its updates, where the community is).
class LauncherSettingsPage final : public IPage {
  public:
    static constexpr std::string_view kId = "settings";

    LauncherSettingsPage(ILanguages &languages, IInterfaceSize &size, IAppearance &appearance, core::online::IEndpoints &endpoints,
                         core::update::IUpdates &updates, IAppControl &app, IDataFolder &data, core::games::IGameService &games,
                         IBackground &background, core::online::AlertSettings alerts, core::online::DiscordStatus discord, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;

  private:
    ILanguages &languages_;
    IInterfaceSize &size_;
    IAppearance &appearance_;
    core::online::IEndpoints &endpoints_;
    core::update::IUpdates &updates_;
    IAppControl &app_;
    IDataFolder &data_;
    core::games::IGameService &games_;
    IBackground &background_;
    core::online::AlertSettings alerts_;
    core::online::DiscordStatus discord_;
    const core::i18n::ITextCatalog &text_;
    int category_ = 0;
    std::string identity_, beholder_; // the fields: what is in use, or what was typed
    std::string typed_version_;       // About's version to install, while it is typed
    std::string drive_;               // the file drive's address field
    std::string pending_identity_;    // the one the restart's question is about
    core::config::DataPlace pending_place_ = core::config::DataPlace::User; // the data move the question is about
    std::string pending_library_;     // the library folder the move's question is about

    float General(kit::Ui &ui, float x0, float y, float x1);
    float Alerts(kit::Ui &ui, float x0, float y, float x1);
    float Looks(kit::Ui &ui, float x0, float y, float x1);
    float Services(kit::Ui &ui, float x0, float y, float x1);
    float About(kit::Ui &ui, float x0, float y, float x1);
    float Data(kit::Ui &ui, float x0, float y, float x1);
    void Invalid(kit::Ui &ui) const;
};

} // namespace infinity::ui
