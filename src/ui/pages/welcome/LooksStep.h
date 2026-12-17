#pragma once

#include <vector>

#include "core/i18n/TextCatalog.h"
#include "ui/nav/Appearance.h"
#include "ui/nav/InterfaceSize.h"
#include "ui/pages/welcome/WelcomeStep.h"

namespace infinity::ui {

// Make it yours: the theme (System, Dark, Light), each a card with a small launcher in its colours, then the size, a
// few quick ones (automatic first), each a card with its "Aa". Both show at once, through the same choices as
// Settings, where every size is.
class LooksStep final : public IWelcomeStep {
  public:
    LooksStep(IAppearance &appearance, IInterfaceSize &size, const core::i18n::ITextCatalog &text)
        : appearance_(appearance), size_(size), text_(text) {}

    std::string Name() const override;
    float Frame(kit::Ui &ui, float x0, float y, float x1, float view_h) override;
    std::string NextLabel() const override;

  private:
    float Themes(kit::Ui &ui, float x0, float y, float x1);
    float Sizes(kit::Ui &ui, float x0, float y, float x1);
    // The sizes offered here: automatic (0), the quick ones, and the player's own when it is none of them.
    std::vector<int> QuickSizes() const;

    IAppearance &appearance_;
    IInterfaceSize &size_;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
