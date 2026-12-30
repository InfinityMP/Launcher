#include "core/games/GameShelf.h"

#include <algorithm>

namespace infinity::core::games {

namespace {

char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// The rank of a state in the shelf's order.
int Rank(ShelfState s) {
    switch (s) {
    case ShelfState::FromRecompLauncher: return 0;
    case ShelfState::NotInstalled: return 1;
    case ShelfState::Installed: return 2;
    }
    return 2;
}

} // namespace

bool NameMatches(std::string_view text, std::string_view search) {
    const auto first = search.find_first_not_of(' '), last = search.find_last_not_of(' ');
    if (first == std::string_view::npos) return true;
    search = search.substr(first, last - first + 1);
    const auto it = std::search(text.begin(), text.end(), search.begin(), search.end(),
                                [](char a, char b) { return Lower(a) == Lower(b); });
    return it != text.end();
}

std::vector<ShelfItem> ArrangeShelf(const IGameCatalog &catalog, const std::vector<LibraryGame> &games,
                                    const std::vector<FoundInstall> &found, std::string_view search) {
    std::vector<ShelfItem> items;
    for (const GameDescriptor &game : catalog.All()) {
        if (!NameMatches(game.Name(), search)) continue;
        ShelfItem item;
        item.game = &game;
        for (const LibraryGame &g : games)
            if (g.entry.game_id == game.Id()) item.listed = &g;
        for (const FoundInstall &f : found)
            if (f.game == &game) item.found = &f;
        if (item.listed) {
            // adopted from Recomp Launcher, still to be set up for Infinity
            const bool to_set_up = item.listed->entry.origin == LibraryEntry::Origin::RecompLauncher && !item.listed->ReadyToPlay();
            item.state = to_set_up ? ShelfState::FromRecompLauncher : ShelfState::Installed;
        } else {
            item.state = item.found && item.found->facts.installed ? ShelfState::FromRecompLauncher : ShelfState::NotInstalled;
        }
        if (game.infinity.own && !item.listed) continue; // just removed
        items.push_back(item);
    }
    std::stable_sort(items.begin(), items.end(), [](const ShelfItem &a, const ShelfItem &b) { return Rank(a.state) < Rank(b.state); });
    return items;
}

} // namespace infinity::core::games
