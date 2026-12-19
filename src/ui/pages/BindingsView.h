#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/games/GameSettings.h"
#include "core/games/SettingText.h"
#include "core/i18n/TextCatalog.h"
#include "ui/host/InputCapture.h"

namespace kit {
class Ui;
}

namespace infinity::ui {

// A game's key bindings in its options: a row for each action (two keys, the controller's button), under their headings,
// and the way back to the defaults. A cell asks for the press in a window of its own, for five seconds. The rows and the
// steps follow mkw-recomp's runtime/ui/menu/binds_page.cpp (v0.1.26, MIT). A change goes to the settings at once (the page
// saves).
class BindingsView {
  public:
    BindingsView(IInputCapture &input, const core::i18n::ITextCatalog &text) : input_(input), text_(text) {}
    ~BindingsView() { Cancel(); }
    BindingsView(const BindingsView &) = delete;
    BindingsView &operator=(const BindingsView &) = delete;

    // The rows of these settings (the ones with a bind), from x0 to x1 at y. Their height.
    float Rows(kit::Ui &ui, core::games::GameSettings &settings, const std::vector<core::games::SettingView> &views,
               const core::games::ISettingText &words, float x0, float y, float x1);
    // The page is left: no press is waited for any more.
    void Cancel();

  private:
    static constexpr int kPadCell = 2;
    float Row(kit::Ui &ui, core::games::GameSettings &settings, const core::games::SettingView &view, const core::games::ISettingText &words,
              float x0, float y, float x1);
    void Wait(kit::Ui &ui, core::games::GameSettings &settings, const std::vector<core::games::SettingView> &views,
              const core::games::ISettingText &words);
    void Change(kit::Ui &ui, core::games::GameSettings &settings, const std::string &id, int cell, const std::string &name);
    std::string KeyText(const std::string &name) const;

    IInputCapture &input_;
    const core::i18n::ITextCatalog &text_;
    std::string waiting_; // the action whose cell waits for a press ("" none)
    int cell_ = 0;
    uint64_t since_ = 0;
    // what the last change took from another action or swapped with it: said under its row for a while
    struct Note {
        std::string id, other, key; // key: the one taken ("" a swap)
        uint64_t until = 0;
    } note_;
};

} // namespace infinity::ui
