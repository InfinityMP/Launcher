#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "ui/nav/PageRegistry.h"
#include "ui/nav/PageStack.h"

using infinity::ui::IPage;
using infinity::ui::PageRegistry;
using infinity::ui::PageStack;

namespace {

// Records what happened to it, in one log shared by every page of a test.
class FakePage final : public IPage {
  public:
    FakePage(std::string id, std::vector<std::string> &log) : id_(std::move(id)), log_(log) {}
    std::string_view Id() const override { return id_; }
    void OnEnter() override { log_.push_back("enter " + id_); }
    void OnLeave() override { log_.push_back("leave " + id_); }
    void Frame(kit::Ui &) override {}

  private:
    std::string id_;
    std::vector<std::string> &log_;
};

struct Fixture {
    std::vector<std::string> log;
    PageRegistry registry;
    PageStack stack{registry};
    Fixture() {
        for (const char *id : {"home", "settings", "about"})
            registry.Register(id, [this, id] { return std::make_unique<FakePage>(id, log); });
    }
};

} // namespace

TEST_CASE_FIXTURE(Fixture, "requests wait for Commit") {
    stack.Reset("home");
    CHECK(stack.Empty());
    stack.Commit(nullptr, 0);
    CHECK(stack.TopId() == "home");
    CHECK(stack.Depth() == 1);
}

TEST_CASE_FIXTURE(Fixture, "push and pop walk the stack, with enter and leave") {
    stack.Reset("home");
    stack.Push("settings");
    stack.Push("about");
    stack.Commit(nullptr, 0);
    CHECK(stack.Depth() == 3);
    CHECK(stack.TopId() == "about");
    stack.Pop();
    stack.Commit(nullptr, 0);
    CHECK(stack.TopId() == "settings");
    CHECK(log == std::vector<std::string>{"enter home", "leave home", "enter settings", "leave settings", "enter about",
                                          "leave about", "enter settings"});
}

TEST_CASE_FIXTURE(Fixture, "the last page is never popped") {
    stack.Reset("home");
    stack.Pop();
    stack.Commit(nullptr, 0);
    CHECK(stack.Depth() == 1);
    CHECK(stack.TopId() == "home");
}

TEST_CASE_FIXTURE(Fixture, "reset leaves nothing to go back to") {
    stack.Reset("home");
    stack.Push("settings");
    stack.Reset("about");
    stack.Commit(nullptr, 0);
    CHECK(stack.Depth() == 1);
    CHECK(stack.TopId() == "about");
}

TEST_CASE_FIXTURE(Fixture, "an unknown page is not opened") {
    stack.Reset("home");
    stack.Push("nowhere");
    stack.Commit(nullptr, 0);
    CHECK(stack.Depth() == 1);
    CHECK(stack.TopId() == "home");
}
