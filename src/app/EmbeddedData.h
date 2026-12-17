#pragma once

#include <string_view>

namespace infinity::app {

// Data built into the executable, so the launcher is one file.
std::string_view EmbeddedEnglishText(); // data/i18n/en.lang

} // namespace infinity::app
