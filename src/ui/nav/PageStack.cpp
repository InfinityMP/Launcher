#include "ui/nav/PageStack.h"

#include <algorithm>

#include "core/log/Log.h"

namespace infinity::ui {

namespace log = core::log;

namespace {

float CubicOut(float t) {
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

} // namespace

PageStack::PageStack(const PageRegistry &registry) : registry_(registry) {}

void PageStack::Push(std::string_view page_id) { pending_.push_back({Request::Kind::Push, std::string(page_id)}); }

void PageStack::Pop() { pending_.push_back({Request::Kind::Pop, {}}); }

void PageStack::Reset(std::string_view page_id) { pending_.push_back({Request::Kind::Reset, std::string(page_id)}); }

void PageStack::Clear() {
    pending_.clear();
    while (!entries_.empty()) {
        entries_.back().page->OnLeave();
        entries_.pop_back();
    }
}

std::string_view PageStack::TopId() const { return entries_.empty() ? std::string_view{} : entries_.back().page->Id(); }

void PageStack::Frame(kit::Ui &ui) {
    if (entries_.empty()) return;
    IPage &page = *entries_.back().page;
    const auto &motion = ui.theme.motion;
    const float elapsed = static_cast<float>(ui.Now() - entered_at_);
    const float duration = slide_ ? motion.page_slide : motion.page_fade;
    const float t = duration > 0 ? CubicOut(elapsed / duration) : 1.0f;

    const int mark = ui.Mark();
    page.Frame(ui);
    if (t < 1.0f) ui.Shift(mark, slide_ ? (1.0f - t) * 80.0f : 0.0f, 0.0f, t), ui.Move();

    if (ui.Pressed(kit::Pad::Back) && !page.OnBack() && entries_.size() > 1) Pop();
}

void PageStack::Commit(kit::Ui *ui, uint64_t now_ms) {
    if (pending_.empty()) return;
    auto requests = std::move(pending_);
    pending_.clear();
    for (const auto &request : requests) {
        switch (request.kind) {
        case Request::Kind::Push: Open(ui, request.page_id, false); break;
        case Request::Kind::Reset: Open(ui, request.page_id, true); break;
        case Request::Kind::Pop:
            if (entries_.size() > 1) Close(ui);
            break;
        }
        entered_at_ = now_ms;
    }
}

void PageStack::Open(kit::Ui *ui, const std::string &page_id, bool reset) {
    auto page = registry_.Create(page_id);
    if (!page) {
        log::Error("navigation: no page \"{}\"", page_id);
        return;
    }
    if (!entries_.empty()) {
        entries_.back().page->OnLeave();
        if (ui) entries_.back().memo = ui->Remember();
    }
    if (reset) {
        entries_.clear();
    }
    log::Info("navigation: {} \"{}\"", reset ? "reset to" : "open", page_id);
    entries_.push_back({std::move(page), {}});
    if (ui) ui->Restore(kit::FocusMemo{});
    entries_.back().page->OnEnter();
    slide_ = !reset;
}

void PageStack::Close(kit::Ui *ui) {
    entries_.back().page->OnLeave();
    log::Info("navigation: back from \"{}\"", entries_.back().page->Id());
    entries_.pop_back();
    if (ui) ui->Restore(entries_.back().memo);
    entries_.back().page->OnEnter();
    slide_ = false;
}

} // namespace infinity::ui
