#include <doctest/doctest.h>

#include <algorithm>
#include <string>

#include "app/EmbeddedData.h"
#include "ui/pages/ChangelogPage.h"

using infinity::ui::ChangelogRelease;
using infinity::ui::ParseChangelog;

TEST_CASE("changelog: every \"## \" a version, its date and its text; the title above left out") {
    const auto releases = ParseChangelog("# Changelog\n\nIntro.\n\n## Unreleased\n\n## 0.2.0 (2027-01-10)\n\n- **New.** Thing.\n"
                                         "```\n## not a version\n```\n\n## 0.1.0 \xE2\x80\x94 2026-12-18\n\nFirst.\n");
    REQUIRE(releases.size() == 3);
    CHECK(releases[0].version == "Unreleased");
    CHECK(releases[0].date.empty());
    CHECK(releases[0].body.empty());
    CHECK(releases[1].version == "0.2.0");
    CHECK(releases[1].date == "2027-01-10");
    CHECK(releases[1].body.starts_with("- **New.** Thing."));
    CHECK(releases[1].body.find("## not a version") != std::string::npos); // inside a code fence: text
    CHECK(releases[2].version == "0.1.0");
    CHECK(releases[2].date == "2026-12-18");
    CHECK(releases[2].body == "First.");
}

TEST_CASE("changelog: the launcher's own has a dated section for its version (CLAUDE.md: every release adds one)") {
    const auto releases = ParseChangelog(infinity::app::EmbeddedChangelog());
    REQUIRE_FALSE(releases.empty());
    const std::string version = INFINITY_VERSION; // the project's

    const auto it = std::find_if(releases.begin(), releases.end(), [&](const ChangelogRelease &r) { return r.version == version; });
    REQUIRE_MESSAGE(it != releases.end(), "CHANGELOG.md has no section for " << version);
    CHECK_FALSE(it->date.empty());
    CHECK_FALSE(it->body.empty());
}
