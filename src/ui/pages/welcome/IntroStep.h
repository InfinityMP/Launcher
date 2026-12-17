#pragma once

#include "core/i18n/TextCatalog.h"
#include "ui/pages/GamePages.h"
#include "ui/pages/welcome/WelcomeStep.h"

namespace infinity::ui {

// Welcome to Infinity: the logo and the name, what Infinity is, and what it gives in three cards; centred in the view.
class IntroStep final : public IWelcomeStep {
  public:
    IntroStep(IBrandArt &brand, const core::i18n::ITextCatalog &text) : brand_(brand), text_(text) {}

    std::string Name() const override;
    float Frame(kit::Ui &ui, float x0, float y, float x1, float view_h) override;
    std::string NextLabel() const override;

  private:
    // The logo beside the name, centred on cx.
    void Brand(kit::Ui &ui, float cx, float y);
    // What Infinity gives: three cards across the column, each card_h high.
    void Points(kit::Ui &ui, float x0, float y, float x1, float card_h);
    float PointsHeight(const kit::Ui &ui, float x0, float x1) const;

    IBrandArt &brand_;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
