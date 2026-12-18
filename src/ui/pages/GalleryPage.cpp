#include "ui/pages/GalleryPage.h"

#include <cstdlib>
#include <string>

namespace infinity::ui {

void GalleryPage::Frame(kit::Ui &ui) {
    const int pages = kit_gallery_pages();
    if (!started_) { // INFINITY_GALLERY_PAGE=keyboard: open on that page (screenshots)
        started_ = true;
        if (const char *want = std::getenv("INFINITY_GALLERY_PAGE"); want && *want)
            for (int i = 0; i < pages; ++i)
                if (std::string(kit_gallery_page_name(i)) == want) state_.page = i;
    }
    if (ui.Pressed(kit::Pad::RB)) state_.page = (state_.page + 1) % pages;
    if (ui.Pressed(kit::Pad::LB)) state_.page = (state_.page + pages - 1) % pages;
    kit_gallery_draw(&ui, &state_);
}

} // namespace infinity::ui
