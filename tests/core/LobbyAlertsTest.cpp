#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "core/online/LobbyAlerts.h"

using namespace infinity::core::online;

namespace {
template <typename F> bool WaitFor(F condition) {
    for (int i = 0; i < 300; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
struct Site {
    std::mutex m;
    std::vector<std::optional<int64_t>> asked;
    PortalResult<AlertList> next;
    PortalResult<AlertList> operator()(std::optional<int64_t> after) {
        const std::lock_guard lock(m);
        asked.push_back(after);
        return next;
    }
    size_t Asked() {
        const std::lock_guard lock(m);
        return asked.size();
    }
};
PortalResult<AlertList> Answer(int64_t seq, std::vector<LobbyAlert> alerts) { return {200, "", AlertList{seq, 0, {"kartmp"}, std::move(alerts)}}; }
} // namespace

TEST_CASE("alerts: the site's answer, without the kinds this launcher does not know") {
    const auto list = ParseAlerts(R"({"now":1766800000,"seq":1766800000123,"every":45,"follows":["kartmp",7],"alerts":[
        {"seq":1766800000100,"kind":"lobby","game":"kartmp","at":1766799990,"players":3},{"seq":1,"kind":"event","game":"kartmp"},{"seq":2,"kind":"lobby"}]})");
    REQUIRE(list);
    CHECK((list->seq == 1766800000123 && list->every == 45 && list->follows == std::vector<std::string>{"kartmp"}));
    REQUIRE(list->alerts.size() == 1);
    CHECK((list->alerts[0].game == "kartmp" && list->alerts[0].seq == 1766800000100 && list->alerts[0].at == 1766799990 && list->alerts[0].players == 3));
    CHECK_FALSE(ParseAlerts(R"({"error":"no"})"));
    CHECK_FALSE(ParseAlerts("no"));
}

TEST_CASE("alerts: the quiet hours go over midnight") {
    CHECK((InQuietHours("22-8", 22) && InQuietHours("22-8", 23) && InQuietHours("22-8", 0) && InQuietHours("22-8", 7)));
    CHECK((!InQuietHours("22-8", 8) && !InQuietHours("22-8", 21)));
    CHECK((InQuietHours("0-8", 0) && !InQuietHours("0-8", 8) && !InQuietHours("0-8", 23)));
    for (const char *none : {"", "22", "22-", "-8", "22-25", "22-8x", "8-8"}) CHECK_FALSE(InQuietHours(none, 8));
}

TEST_CASE("alerts: what opens while the player cannot be told waits in its place") {
    Site site;
    site.next = Answer(100, {{90, 0, "kartmp", 1}}); // the first answer only says where the list ends
    LobbyAlerts alerts([&](auto after) { return site(after); }, std::chrono::milliseconds(5));
    REQUIRE(WaitFor([&] { return site.Asked() == 1; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK((site.Asked() == 1 && alerts.Take().empty())); // playing: only the place in the list is known
    alerts.CanTell(true);
    REQUIRE(WaitFor([&] { return site.Asked() >= 2; }));
    CHECK((alerts.Follows() == std::vector<std::string>{"kartmp"}));
    {
        const std::lock_guard lock(site.m);
        CHECK((!site.asked[0] && site.asked[1] == 100));
        site.next = Answer(120, {{110, 0, "kartmp", 2}});
    }
    std::vector<LobbyAlert> come;
    CHECK(WaitFor([&] { return !(come = alerts.Take()).empty() && come.back().players == 2; }));
    alerts.CanTell(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    alerts.Take();
    size_t before = site.Asked();
    {
        const std::lock_guard lock(site.m);
        site.next = Answer(140, {{130, 0, "kartmp", 5}});
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK((site.Asked() == before && alerts.Take().empty()));
    alerts.CanTell(true); // the game is over
    REQUIRE(WaitFor([&] { return !(come = alerts.Take()).empty(); }));
    CHECK(come.front().players == 5);
    const std::lock_guard lock(site.m);
    CHECK(site.asked[before] == 120);
}

TEST_CASE("alerts: a site that has none is asked again much later") {
    Site site;
    site.next = {404, "", std::nullopt};
    const auto began = std::chrono::steady_clock::now();
    LobbyAlerts alerts([&](auto after) { return site(after); }, std::chrono::milliseconds(2));
    REQUIRE(WaitFor([&] { return site.Asked() == 2; }));
    CHECK(std::chrono::steady_clock::now() - began >= std::chrono::milliseconds(200)); // 120 pauses, not one
}