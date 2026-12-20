#pragma once

#include "core/games/GamePackUpdates.h"
#include "core/games/NewGames.h"
#include "core/i18n/GameTexts.h"
#include "core/identity/Session.h"
#include "core/online/Endpoints.h"
#include "core/online/OnlineStatus.h"
#include "core/update/SelfUpdate.h"
#include "ui/nav/DeviceStatus.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// What the shell's pages show around the games: the launcher's logo, the avatars, the machine's battery and network,
// and the network's games (who plays, on which servers).
struct ShellServices {
    IBrandArt &brand;
    IRemotePictures &pictures;
    IDeviceStatus &device;
    core::online::IOnlineStatus &online;
    core::online::IEndpoints &endpoints;
    core::update::IUpdates &updates; // the launcher's own
    core::games::IGamePackUpdates &game_packs; // the game library's
    core::games::INewGames &new_games; // those that came with it, to be announced
    const core::i18n::IGameTexts &game_texts;
    core::identity::IPrivacyConsent &consent;
};

} // namespace infinity::ui