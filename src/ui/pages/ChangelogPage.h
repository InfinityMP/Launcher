#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/i18n/TextCatalog.h"
#include "core/update/SelfUpdate.h"
#include "ui/kit/text/kit_doc.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"

namespace infinity::ui {

// A version of CHANGELOG.md: "## 0.1.1 (2026-12-18)" (or "## 0.1.1 — 2026-12-18"), and what it changed.
struct ChangelogRelease {
    std::string version;  // "0.1.1"; "Unreleased" for what is coming
    std::string date;     // "2026-12-18"; "" when the heading has none
    std::string body;     // its Markdown
};
// Every "## " section of a changelog, in its order (newest first); the text above the first is left out. Pure.
std::vector<ChangelogRelease> ParseChangelog(std::string_view markdown);

// What's new, under the bell on Home: every version of the launcher from its own CHANGELOG.md (built into it, so a
// launcher copied in alone still has its own), its version marked. While a newer one is out, a banner opens the page:
// update it now, or not now.
class ChangelogPage final : public IPage {
  public:
    static constexpr std::string_view kId = "whatsnew";

    ChangelogPage(core::update::IUpdates &updates, IAppControl &app, std::string_view changelog, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;

  private:
    // The update's banner at y, from x0 to x1; its height (0: none to show).
    float Banner(kit::Ui &ui, float x0, float y, float x1);
    float ReleaseHeader(kit::Ui &ui, const ChangelogRelease &r, float x0, float y);

    core::update::IUpdates &updates_;
    IAppControl &app_;
    const core::i18n::ITextCatalog &text_;
    std::vector<ChangelogRelease> releases_;
    std::vector<kit::Doc> docs_; // releases_[i]'s body, laid out
    bool banner_closed_ = false; // "Not now" on this visit
};

} // namespace infinity::ui
