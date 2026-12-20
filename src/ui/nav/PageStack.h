#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ui/kit/widgets/kit.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/PageRegistry.h"

namespace infinity::ui {

// The pages the player went through, the current one on top. Implements INavigator: requests made while a page
// draws are queued and applied by Commit at the end of the frame. Each page's focus and scroll are remembered while
// another is on top of it, and a page slides in when pushed, as the MKWMP launcher's did.
class PageStack final : public INavigator {
  public:
    explicit PageStack(const PageRegistry &registry);

    // INavigator
    void Push(std::string_view page_id) override;
    void Pop() override;
    void Reset(std::string_view page_id) override;

    // Draws the current page (with its slide while it comes in), then answers Back if the page left it unused.
    void Frame(kit::Ui &ui);
    // Applies the queued requests. `ui` may be null (tests): then no focus is remembered or given back.
    void Commit(kit::Ui *ui, uint64_t now_ms);

    // Closes every page now, and drops what was asked: between two frames, before what the pages hold goes (the game
    // library reloaded).
    void Clear();
    bool Empty() const { return entries_.empty(); }
    std::size_t Depth() const { return entries_.size(); }
    std::string_view TopId() const;

  private:
    struct Entry {
        std::unique_ptr<IPage> page;
        kit::FocusMemo memo;
    };
    struct Request {
        enum class Kind { Push, Pop, Reset } kind;
        std::string page_id;
    };

    void Open(kit::Ui *ui, const std::string &page_id, bool reset);
    void Close(kit::Ui *ui);

    const PageRegistry &registry_;
    std::vector<Entry> entries_;
    std::vector<Request> pending_;
    uint64_t entered_at_ = 0; // when the top page arrived (its slide)
    bool slide_ = false;      // the top page was pushed (slides in) rather than returned to (fades in)
};

} // namespace infinity::ui
