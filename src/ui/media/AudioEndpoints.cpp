#include "ui/media/AudioEndpoints.h"

#ifdef _WIN32

#include <windows.h>
#include <mmdeviceapi.h>
#include <propidl.h>

namespace infinity::ui::media {

namespace {

// Spelled here, so nothing depends on an import library having them.
constexpr CLSID kMMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
constexpr IID kIMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
constexpr PROPERTYKEY kFriendlyName = {{0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};

std::string Utf8(const wchar_t *w) {
    if (!w || !*w) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr);
    return out;
}

template <typename T> void Release(T *&p) {
    if (p) p->Release();
    p = nullptr;
}

std::string FriendlyName(IMMDevice *device) {
    std::string name;
    IPropertyStore *props = nullptr;
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props))) {
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(props->GetValue(kFriendlyName, &v)) && v.vt == VT_LPWSTR) name = Utf8(v.pwszVal);
        PropVariantClear(&v);
    }
    Release(props);
    return name;
}

} // namespace

std::vector<MediaDevice> SystemAudioEndpoints(bool capture) {
    std::vector<MediaDevice> out;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); // the window's thread has COM already: S_FALSE
    IMMDeviceEnumerator *enumerator = nullptr;
    IMMDeviceCollection *all = nullptr;
    UINT count = 0;
    if (SUCCEEDED(CoCreateInstance(kMMDeviceEnumerator, nullptr, CLSCTX_ALL, kIMMDeviceEnumerator, reinterpret_cast<void **>(&enumerator))) &&
        SUCCEEDED(enumerator->EnumAudioEndpoints(capture ? eCapture : eRender, DEVICE_STATE_ACTIVE, &all)) && SUCCEEDED(all->GetCount(&count)))
        for (UINT i = 0; i < count; ++i) {
            IMMDevice *device = nullptr;
            LPWSTR id = nullptr;
            if (SUCCEEDED(all->Item(i, &device)) && SUCCEEDED(device->GetId(&id))) {
                MediaDevice d{Utf8(id), FriendlyName(device)};
                if (d.name.empty()) d.name = d.id;
                if (!d.id.empty()) out.push_back(std::move(d));
            }
            if (id) CoTaskMemFree(id);
            Release(device);
        }
    Release(all);
    Release(enumerator);
    if (SUCCEEDED(com)) CoUninitialize();
    return out;
}

} // namespace infinity::ui::media

#else

namespace infinity::ui::media {

std::vector<MediaDevice> SystemAudioEndpoints(bool) { return {}; }

} // namespace infinity::ui::media

#endif
