#include "ui/pages/welcome/WelcomeFlow.h"

namespace infinity::ui {

WelcomeFlow::WelcomeFlow(IFirstRun &first_run)
    : first_run_(first_run), step_(first_run.Welcomed() ? WelcomeStep::Discord : WelcomeStep::Welcome) {}

void WelcomeFlow::Next() {
    if (step_ == WelcomeStep::Discord) return;
    step_ = static_cast<WelcomeStep>(Index() + 1);
    if (step_ == WelcomeStep::Discord) first_run_.MarkWelcomed();
}

bool WelcomeFlow::Back() {
    if (step_ == WelcomeStep::Welcome) return false;
    step_ = static_cast<WelcomeStep>(Index() - 1);
    return true;
}

} // namespace infinity::ui
