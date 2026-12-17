#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "ui/nav/Page.h"

namespace infinity::ui {

// Pages by id, each made on demand by its factory. New pages register here; nothing else changes (open for
// extension: the navigator and the application never name a page).
class PageRegistry {
  public:
    using Factory = std::function<std::unique_ptr<IPage>()>;

    void Register(std::string id, Factory factory);
    bool Has(std::string_view id) const;
    // A new instance of the page, or null for an unknown id.
    std::unique_ptr<IPage> Create(std::string_view id) const;
    std::vector<std::string> Ids() const;

  private:
    std::map<std::string, Factory, std::less<>> factories_;
};

} // namespace infinity::ui
