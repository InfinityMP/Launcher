#include "app/EmbeddedData.h"

namespace infinity::app {

namespace {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
constexpr char kEnglish[] = {
#embed "../../data/i18n/en.lang"
    , '\0'};
#pragma clang diagnostic pop

} // namespace

std::string_view EmbeddedEnglishText() { return {kEnglish, sizeof kEnglish - 1}; }

} // namespace infinity::app
