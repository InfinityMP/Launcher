#pragma once

#include <cstdint>
#include <string>

#include "core/i18n/TextCatalog.h"
#include "core/update/UpdateInstall.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::updater {

// What the player asked for in the window.
enum class UpdaterAction { None, StartLauncher, Close };

// infinity-updater's one page: the update's versions, its stages (waiting for the launcher, unpacking, replacing in
// place, post-install, starting the launcher) each with its state, the stage at work with its progress and file or
// step, and after a failure why, with a way to start the launcher as it is and a way to close.
class UpdaterView {
  public:
    explicit UpdaterView(const core::i18n::ITextCatalog &text) : text_(text) {}
    UpdaterAction Frame(kit::Ui &ui, const core::update::InstallProgress &p, const std::string &from, const std::string &to);

  private:
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::updater
