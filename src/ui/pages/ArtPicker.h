#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/games/SteamGridDb.h"
#include "core/i18n/TextCatalog.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Pictures.h"

namespace infinity::ui {

// A game's pictures picked from SteamGridDB, over the whole page: the search (it follows the typing), the games it finds, the
// kinds of picture, and the game's pictures of the kind shown, a page of them at a time.
class ArtPicker {
  public:
    ArtPicker(core::games::SteamGridDb &source, IRemotePictures &pictures, const core::i18n::ITextCatalog &text) : source_(source), pictures_(pictures), text_(text) {}

    struct Choice {
        core::games::ArtPart part = core::games::ArtPart::Cover;
        std::optional<core::games::ArtPicture> picture; // none: the one there was is taken away
    };
    // On that kind, looking for name (the search made before stays while name is the same).
    void Open(core::games::ArtPart part, const std::string &name);
    void Show(core::games::ArtPart part); // another kind, while it is open
    bool IsOpen() const { return open_; }
    void Close();
    void Forget(); // what was searched for: another game's pictures are next
    // has: the kinds with a picture; chosen: the ids of those picked here.
    std::optional<Choice> Frame(kit::Ui &ui, const std::map<core::games::ArtPart, bool> &has, const std::map<core::games::ArtPart, int> &chosen, std::vector<kit::Hint> &hints);

  private:
    void Follow(kit::Ui &ui); // the typing, then the games found
    float Games(kit::Ui &ui, const core::games::ArtGames &found, float x0, float y, float x1);
    std::optional<core::games::ArtPicture> Grid(kit::Ui &ui, const core::games::ArtPictures &shown, int chosen, float x0, float y, float x1, float top, float bottom, float *height);
    void Trouble(kit::Ui &ui, const std::string &error, float x0, float y, float x1);
    void Look(int game, int page);

    core::games::SteamGridDb &source_;
    IRemotePictures &pictures_;
    const core::i18n::ITextCatalog &text_;
    bool open_ = false;
    int part_ = 0; // of kArtParts
    std::string name_;            // the game's, as Open had it
    std::string search_, typed_;  // the field's text, and what it holds while it is typed in
    uint64_t typed_at_ = 0;
    std::string focus_;           // what the next frame puts the focus on
    int game_ = 0, page_ = 0;
};

} // namespace infinity::ui
