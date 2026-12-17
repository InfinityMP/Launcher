#include <doctest/doctest.h>

#include <memory>

#include "core/i18n/TextCatalog.h"

using infinity::core::i18n::FallbackCatalog;
using infinity::core::i18n::LangCatalog;

TEST_CASE("a .lang file is read as key = value lines") {
    const auto catalog = LangCatalog::Parse("\xEF\xBB\xBF# a comment\n"
                                            "\n"
                                            "home.add_game = Add a game\r\n"
                                            "  spaced.key   =   trimmed value  \n"
                                            "multi = one\\ntwo\n"
                                            "no equals sign here\n"
                                            " = no key\n"
                                            "equals = a = b\n");
    CHECK(catalog.Size() == 4);
    CHECK(catalog.Get("home.add_game") == "Add a game");
    CHECK(catalog.Get("spaced.key") == "trimmed value");
    CHECK(catalog.Get("multi") == "one\ntwo");
    CHECK(catalog.Get("equals") == "a = b");
}

TEST_CASE("a missing text shows its key") {
    const auto catalog = LangCatalog::Parse("a = A\n");
    CHECK_FALSE(catalog.Find("missing").has_value());
    CHECK(catalog.Get("missing") == "missing");
}

TEST_CASE("a later line wins over an earlier one") {
    const auto catalog = LangCatalog::Parse("a = first\na = second\n");
    CHECK(catalog.Get("a") == "second");
}

TEST_CASE("a language falls back to English for what it lacks") {
    auto english = std::make_shared<LangCatalog>(LangCatalog::Parse("a = A\nb = B\n"));
    auto spanish = std::make_shared<LangCatalog>(LangCatalog::Parse("a = Á\n"));
    const FallbackCatalog catalog(spanish, english);
    CHECK(catalog.Get("a") == "Á");
    CHECK(catalog.Get("b") == "B");
    CHECK(catalog.Get("c") == "c");
}
