#include "core/identity/QrCode.h"

#include <cstdint>

extern "C" {
#include "third_party/qrcodegen.h"
}

namespace infinity::core::identity {

QrCode QrCode::Encode(const std::string &text) {
    QrCode code;
    std::vector<uint8_t> temp(qrcodegen_BUFFER_LEN_MAX), qr(qrcodegen_BUFFER_LEN_MAX);
    if (!qrcodegen_encodeText(text.c_str(), temp.data(), qr.data(), qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return code;
    code.size_ = qrcodegen_getSize(qr.data());
    code.modules_.resize(static_cast<std::size_t>(code.size_ * code.size_));
    for (int y = 0; y < code.size_; ++y)
        for (int x = 0; x < code.size_; ++x) code.modules_[static_cast<std::size_t>(y * code.size_ + x)] = qrcodegen_getModule(qr.data(), x, y);
    return code;
}

} // namespace infinity::core::identity
