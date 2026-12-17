#pragma once

#include <string>
#include <vector>

namespace infinity::core::identity {

// A QR code of a text (the sign-in page's address, for a phone): Size() x Size() modules, row by row.
class QrCode {
  public:
    // Empty (Size 0) when the text does not fit a QR code.
    static QrCode Encode(const std::string &text);
    int Size() const { return size_; }
    bool Dark(int x, int y) const { return modules_[static_cast<std::size_t>(y * size_ + x)]; }

  private:
    int size_ = 0;
    std::vector<bool> modules_;
};

} // namespace infinity::core::identity
