#include <doctest/doctest.h>

#include "core/update/Releases.h"

using namespace infinity::core::update;

TEST_CASE("a typed version is looked for under the tags a release may have") {
    CHECK(TagsFor("0.1.9") == std::vector<std::string>{"v0.1.9", "0.1.9"});
    CHECK(TagsFor(" v0.2.0 ") == std::vector<std::string>{"v0.2.0", "0.2.0"});
    CHECK(TagsFor("1.0-rc1") == std::vector<std::string>{"v1.0-rc1", "1.0-rc1"});
    CHECK(TagsFor("").empty());
    CHECK(TagsFor("../x").empty());
    CHECK(TagsFor("0.1 9").empty());
}

TEST_CASE("GitHub's releases feed gives each release's tag, stage and notes, without its API") {
    const char *atom = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xml:lang="en-US">
  <link type="text/html" rel="alternate" href="https://github.com/InfinityMP/Launcher/releases"/>
  <title>Release notes from Launcher</title>
  <entry>
    <id>tag:github.com,2008:Repository/1/v0.2.0-rc1</id>
    <link rel="alternate" type="text/html" href="https://github.com/InfinityMP/Launcher/releases/tag/v0.2.0-rc1"/>
    <title>Infinity Launcher 0.2.0-rc1</title>
    <content type="html">&lt;p&gt;Trying&lt;/p&gt;</content>
  </entry>
  <entry>
    <id>tag:github.com,2008:Repository/1/v0.1.8</id>
    <link rel="alternate" type="text/html" href="https://github.com/InfinityMP/Launcher/releases/tag/v0.1.8"/>
    <title>Infinity Launcher 0.1.8</title>
    <content type="html">&lt;ul&gt;
&lt;li&gt;&lt;strong&gt;Accents work.&lt;/strong&gt; A name like &lt;code&gt;Juegos ñ&lt;/code&gt; Infinity&#39;s &amp;amp; yours.&lt;/li&gt;
&lt;/ul&gt;</content>
  </entry>
</feed>)";
    const auto feed = ParseReleasesAtom(atom);
    REQUIRE(feed);
    REQUIRE(feed->size() == 2);
    CHECK((*feed)[0].tag == "v0.2.0-rc1");
    CHECK((*feed)[0].prerelease);
    CHECK((*feed)[1].tag == "v0.1.8");
    CHECK((*feed)[1].version == "0.1.8");
    CHECK_FALSE((*feed)[1].prerelease);
    CHECK((*feed)[1].notes == "- Accents work. A name like Juegos ñ Infinity's & yours.");
    // the newest finished one is the latest
    REQUIRE(NewestRelease(*feed));
    CHECK(NewestRelease(*feed)->tag == "v0.1.8");
    CHECK_FALSE(ParseReleasesAtom("<html>not found</html>"));
}

TEST_CASE("a release's files and their SHA-256 come from its assets page") {
    const char *html = R"(
<svg><path d="M2.5 5.677v5.372"></path></svg>
          <a href="/InfinityMP/Launcher/releases/download/v0.1.8/infinity-launcher-linux-x86_64" rel="nofollow" data-turbo="false" class="wb-break-all">
            <span class="text-bold">infinity-launcher-linux-x86_64</span>
          </a>
    <span data-view-component="true" class="Truncate-text">sha256:285103262C05B49C7516D59F743BC76C3D21DA9FB3AD928AB1690EAD49AF5DC8</span>
  <clipboard-copy id="clipboard-button-sha256:285103262c05b49c7516d59f743bc76c3d21da9fb3ad928ab1690ead49af5dc8" value="sha256:2851"></clipboard-copy>
          <a href="/InfinityMP/Launcher/releases/download/v0.1.8/SHA256SUMS" rel="nofollow">
            <span class="text-bold">SHA256SUMS</span></a>
    <span class="Truncate-text">sha256:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa</span>
          <a href="/InfinityMP/Launcher/releases/download/v0.1.8/old%20name.zip" rel="nofollow">old name.zip</a>
          <a href="/InfinityMP/Launcher/archive/refs/tags/v0.1.8.zip" rel="nofollow">Source code (zip)</a>
          <a href="/InfinityMP/Launcher/releases/download/v0.1.7/other.zip">a file of another release</a>
)";
    const auto assets = ParseExpandedAssets(html, "v0.1.8");
    REQUIRE(assets.size() == 3);
    CHECK(assets[0].name == "infinity-launcher-linux-x86_64");
    CHECK(assets[0].url == "https://github.com/InfinityMP/Launcher/releases/download/v0.1.8/infinity-launcher-linux-x86_64");
    CHECK(assets[0].sha256 == "285103262c05b49c7516d59f743bc76c3d21da9fb3ad928ab1690ead49af5dc8");
    CHECK(assets[1].name == "SHA256SUMS");
    CHECK(assets[1].sha256 == std::string(64, 'a'));
    // a file without a digest is listed without one (never installed then)
    CHECK(assets[2].name == "old name.zip");
    CHECK(assets[2].sha256.empty());
}
