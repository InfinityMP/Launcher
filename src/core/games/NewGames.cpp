#include "core/games/NewGames.h"

#include <algorithm>
#include <charconv>

namespace infinity::core::games {

namespace {

constexpr std::string_view kKnown = "games_known", kFresh = "games_new";

std::vector<std::string> Split(const std::string &list) {
    std::vector<std::string> out;
    for (size_t at = 0; at < list.size();) {
        const size_t end = std::min(list.find(',', at), list.size());
        if (end > at) out.push_back(list.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

bool Has(const std::vector<std::string> &list, std::string_view id) { return std::find(list.begin(), list.end(), id) != list.end(); }

} // namespace

NewGames::NewGames(settings::ISettings &settings, std::vector<std::string> games, int64_t now, const std::vector<std::string> &quiet)
    : settings_(settings), now_(now), known_(Split(settings.Get(kKnown))) {
    if (known_.empty()) {
        known_ = std::move(games);
        if (!known_.empty()) Keep();
        return;
    }
    for (std::string &id : games)
        if (!Has(known_, id)) waiting_.push_back(std::move(id));
    for (const std::string &item : Split(settings.Get(kFresh))) {
        const size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        Fresh f{item.substr(0, eq), 0};
        std::from_chars(item.data() + eq + 1, item.data() + item.size(), f.since);
        if (f.since <= now_ && now_ - f.since < kNewFor) fresh_.push_back(std::move(f)); // the others are no longer new
    }
    for (const std::string &id : quiet) Announced(id);
}

void NewGames::Announced(std::string_view id) {
    const auto it = std::find(waiting_.begin(), waiting_.end(), id);
    if (it == waiting_.end()) return;
    known_.push_back(*it);
    fresh_.push_back({*it, now_});
    waiting_.erase(it);
    Keep();
}

bool NewGames::IsNew(std::string_view id) const {
    return Has(waiting_, id) || std::any_of(fresh_.begin(), fresh_.end(), [&](const Fresh &f) { return f.id == id; });
}

void NewGames::Keep() {
    std::string known, fresh;
    for (const std::string &id : known_) known += (known.empty() ? "" : ",") + id;
    for (const Fresh &f : fresh_) fresh += (fresh.empty() ? "" : ",") + f.id + "=" + std::to_string(f.since);
    settings_.Set(kKnown, known);
    settings_.Set(kFresh, fresh);
}

} // namespace infinity::core::games
