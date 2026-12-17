#include <doctest/doctest.h>

#include "ui/pages/welcome/WelcomeFlow.h"

using infinity::ui::WelcomeFlow;
using infinity::ui::WelcomeStep;

namespace {

struct FakeFirstRun final : infinity::ui::IFirstRun {
    bool welcomed = false;
    int marks = 0;
    bool Welcomed() const override { return welcomed; }
    void MarkWelcomed() override { welcomed = true, ++marks; }
};

} // namespace

TEST_CASE("a first run starts at Welcome and goes through every step") {
    FakeFirstRun first_run;
    WelcomeFlow flow(first_run);
    CHECK(flow.Step() == WelcomeStep::Welcome);
    CHECK_FALSE(flow.Back());
    flow.Next();
    CHECK(flow.Step() == WelcomeStep::Language);
    flow.Next();
    CHECK(flow.Step() == WelcomeStep::Looks);
    CHECK_FALSE(first_run.welcomed);
    flow.Next();
    CHECK(flow.Step() == WelcomeStep::Discord);
    CHECK(first_run.welcomed);
    flow.Next(); // nothing past the sign-in
    CHECK(flow.Step() == WelcomeStep::Discord);
    CHECK(first_run.marks == 1);
}

TEST_CASE("after the first run the welcome starts at the sign-in, and Back reaches the others") {
    FakeFirstRun first_run;
    first_run.welcomed = true;
    WelcomeFlow flow(first_run);
    CHECK(flow.Step() == WelcomeStep::Discord);
    CHECK(flow.Back());
    CHECK(flow.Step() == WelcomeStep::Looks);
    CHECK(flow.Back());
    CHECK(flow.Back());
    CHECK(flow.Step() == WelcomeStep::Welcome);
    CHECK_FALSE(flow.Back());
}
