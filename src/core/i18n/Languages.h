#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/i18n/TextCatalog.h"

namespace infinity::core::i18n {

// The language among `available` (codes as the catalogs are named: "en", "pt-BR", "es-419", "zh-Hans"...) that best
// matches the system's preferred locales, in their order ("pt_BR", "zh-TW", "es-MX", "fr"...): the exact one, then
// the regional variant the locale belongs to, then the language alone. "en" when none matches.
std::string MatchLocale(const std::vector<std::string> &preferred, const std::vector<std::string> &available);

// The catalog the pages read: one object for the launcher's whole life, whose language changes under it (pages keep
// a reference, never a copy).
class LiveCatalog final : public ITextCatalog {
  public:
    explicit LiveCatalog(std::shared_ptr<const ITextCatalog> current) : current_(std::move(current)) {}
    void Set(std::shared_ptr<const ITextCatalog> current) { current_ = std::move(current); }
    std::optional<std::string_view> Find(std::string_view key) const override { return current_->Find(key); }

  private:
    std::shared_ptr<const ITextCatalog> current_;
};

} // namespace infinity::core::i18n
