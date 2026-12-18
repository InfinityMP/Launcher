#pragma once

#include "ui/kit/widgets/kit_gallery.h"
#include "ui/nav/Page.h"

namespace infinity::ui {

// The kit's gallery: every widget in a few states, a page at a time (LB / RB). For development and screenshots.
class GalleryPage final : public IPage {
  public:
    static constexpr std::string_view kId = "gallery";

    std::string_view Id() const override { return kId; }
    void Frame(kit::Ui &ui) override;

  private:
    KitGallery state_;
    bool started_ = false;
};

} // namespace infinity::ui
