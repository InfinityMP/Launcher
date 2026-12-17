#include "ui/nav/PageRegistry.h"

namespace infinity::ui {

void PageRegistry::Register(std::string id, Factory factory) { factories_.insert_or_assign(std::move(id), std::move(factory)); }

bool PageRegistry::Has(std::string_view id) const { return factories_.find(id) != factories_.end(); }

std::unique_ptr<IPage> PageRegistry::Create(std::string_view id) const {
    const auto it = factories_.find(id);
    return it == factories_.end() ? nullptr : it->second();
}

std::vector<std::string> PageRegistry::Ids() const {
    std::vector<std::string> ids;
    ids.reserve(factories_.size());
    for (const auto &[id, factory] : factories_) ids.push_back(id);
    return ids;
}

} // namespace infinity::ui
