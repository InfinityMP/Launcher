#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/i18n/TextCatalog.h"
#include "core/identity/Session.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"

namespace infinity::ui {

// The Identity Provider's privacy policy, to read and accept: the games' online mods need the consent before they
// take a seat. Home opens it once a session asks for it; Back leaves it for later (online play waits).
class PrivacyPage final : public IPage {
  public:
    static constexpr std::string_view kId = "privacy";

    PrivacyPage(INavigator &navigator, core::identity::IPrivacyConsent &consent, const core::i18n::ITextCatalog &text)
        : navigator_(navigator), consent_(consent), text_(text) {}

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;

  private:
    INavigator &navigator_;
    core::identity::IPrivacyConsent &consent_;
    const core::i18n::ITextCatalog &text_;
};

// The policy's Markdown as the page draws it: headings and paragraphs, a list item one paragraph with its bullet;
// emphasis marks and links taken off (the text stays). Pure.
struct PolicyBlock {
    bool heading = false;
    std::string text;
};
std::vector<PolicyBlock> PolicyBlocks(std::string_view markdown);

} // namespace infinity::ui
