#include "ui/pages/GalleryPage.h"

namespace infinity::ui {

void GalleryPage::Frame(kit::Ui &ui) {
    const int pages = kit_gallery_pages();
    if (ui.Pressed(kit::Pad::RB)) state_.page = (state_.page + 1) % pages;
    if (ui.Pressed(kit::Pad::LB)) state_.page = (state_.page + pages - 1) % pages;
    kit_gallery_draw(&ui, &state_);
}

} // namespace infinity::ui
