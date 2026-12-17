#pragma once

#include <map>
#include <string>

#include "core/games/GameSettings.h"
#include "core/i18n/TextCatalog.h"

namespace kit {
class Ui;
}

namespace infinity::ui {

// A manifest's word (a setting's label, its help, a category): the launcher's text when it is one of its keys
// (Infinity's own options are written so, and are translated), else as the manifest writes it.
std::string ManifestWord(const core::i18n::ITextCatalog &text, const std::string &word);

// One setting of a manifest as the recomps' menus draw it: a toggle for a switch, a range for a slider, a choice
// otherwise (a value set elsewhere shown as Custom). A change goes to settings at once (the page saves). slides keeps a
// slider's value while it moves. Not for a device setting (the page lists the devices). Its height.
float SettingRow(kit::Ui &ui, core::games::GameSettings &settings, const core::games::SettingView &view,
                 const core::i18n::ITextCatalog &text, std::map<std::string, float> &slides, const std::string &id_prefix, float x0,
                 float y, float x1);

} // namespace infinity::ui
