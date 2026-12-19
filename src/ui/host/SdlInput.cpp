#include "ui/host/SdlInput.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "ui/host/InputNames.h"

namespace infinity::ui {

namespace {

using kit::Bit;
using kit::Pad;

// A key as a button, 0 for none. The names the hint bar shows for them are kit::Strings.key_names.
uint32_t KeyButton(SDL_Scancode sc, bool typing) {
    switch (sc) {
    case SDL_SCANCODE_UP: return Bit(Pad::Up);
    case SDL_SCANCODE_DOWN: return Bit(Pad::Down);
    case SDL_SCANCODE_LEFT: return Bit(Pad::Left);
    case SDL_SCANCODE_RIGHT: return Bit(Pad::Right);
    default: break;
    }
    if (typing) return 0;
    switch (sc) {
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE: return Bit(Pad::Accept);
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE: return Bit(Pad::Back);
    case SDL_SCANCODE_DELETE: // a binding's cell: Delete clears it, as X
    case SDL_SCANCODE_X: return Bit(Pad::X);
    case SDL_SCANCODE_F: return Bit(Pad::Y);
    case SDL_SCANCODE_Q: return Bit(Pad::LB);
    case SDL_SCANCODE_E: return Bit(Pad::RB);
    case SDL_SCANCODE_F1: return Bit(Pad::Start);
    case SDL_SCANCODE_F2: return Bit(Pad::Select);
    default: return 0;
    }
}

float Axis(SDL_Gamepad *pad, SDL_GamepadAxis axis) {
    return std::clamp(static_cast<float>(SDL_GetGamepadAxis(pad, axis)) / 32767.0f, -1.0f, 1.0f);
}

bool HidKeyForField(uint32_t hid) { return (hid >= 4 && hid <= 42) || hid == 44 || hid == 45 || (hid >= 88 && hid <= 98); }

} // namespace

SdlInput::SdlInput() {
    // a finger is the pointer through its own events: SDL's mouse copies of them would press twice
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    // the kit has its own keyboard: the system's (Steam's) never comes up for a field
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    RefreshPads();
}

SdlInput::~SdlInput() {
    for (SDL_Gamepad *&pad : pads_) {
        if (pad) SDL_CloseGamepad(pad);
        pad = nullptr;
    }
}

void SdlInput::RefreshPads() {
    for (SDL_Gamepad *&pad : pads_) {
        if (pad) SDL_CloseGamepad(pad);
        pad = nullptr;
    }
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count && i < kPads; ++i) {
        const auto slot = static_cast<std::size_t>(i);
        pads_[slot] = SDL_OpenGamepad(ids[i]);
        east_accepts_[slot] = pads_[slot] && SDL_GetGamepadButtonLabel(pads_[slot], SDL_GAMEPAD_BUTTON_EAST) == SDL_GAMEPAD_BUTTON_LABEL_A;
    }
    SDL_free(ids);
}

void SdlInput::Event(const SDL_Event &e) {
    if (capture_) return CaptureEvent(e);
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        const auto hid = static_cast<uint32_t>(e.key.scancode);
        if (in_place_) { // the field takes every key, held ones repeating; none is a button
            keys_.push_back({hid, (e.key.mod & SDL_KMOD_SHIFT) != 0, (e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0});
            break;
        }
        if (typing_ && !e.key.repeat && HidKeyForField(hid)) keys_.push_back({hid, (e.key.mod & SDL_KMOD_SHIFT) != 0});
        else if (typing_ && e.key.scancode == SDL_SCANCODE_BACKSPACE) keys_.push_back({42, false}); // held: it repeats
        const uint32_t button = KeyButton(e.key.scancode, typing_);
        if (button && !e.key.repeat) key_pressed_ |= button; // the kit repeats a held direction itself
        key_held_ |= button;
        break;
    }
    case SDL_EVENT_KEY_UP: key_held_ &= ~KeyButton(e.key.scancode, false); break;
    case SDL_EVENT_TEXT_INPUT:
        if (in_place_ && e.text.text) text_ += e.text.text;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: key_held_ = 0; break; // the key ups went to another window
    case SDL_EVENT_MOUSE_MOTION:
        if (finger_down_) break;
        x_ = e.motion.x, y_ = e.motion.y;
        pointer_valid_ = true, touch_ = false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        if (finger_down_) break;
        const bool down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        x_ = e.button.x, y_ = e.button.y;
        pointer_valid_ = true, touch_ = false;
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (down && !pointer_down_) pressed_ = true;
            if (!down && pointer_down_) released_ = true;
            pointer_down_ = down;
        } else if (e.button.button == SDL_BUTTON_X1 && down) {
            back_ = true;
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: wheel_ += e.wheel.y; break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (!pointer_down_ && !touch_) pointer_valid_ = false;
        break;
    case SDL_EVENT_FINGER_DOWN:
        if (finger_down_) break; // one finger is the pointer; the others are not
        finger_ = e.tfinger.fingerID, finger_down_ = true;
        x_ = e.tfinger.x, y_ = e.tfinger.y;
        pointer_valid_ = true, touch_ = true, finger_gone_ = false;
        if (!pointer_down_) pressed_ = true;
        pointer_down_ = true;
        break;
    case SDL_EVENT_FINGER_MOTION:
        if (finger_down_ && e.tfinger.fingerID == finger_) x_ = e.tfinger.x, y_ = e.tfinger.y;
        break;
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        if (!finger_down_ || e.tfinger.fingerID != finger_) break;
        x_ = e.tfinger.x, y_ = e.tfinger.y;
        finger_down_ = false;
        if (pointer_down_) released_ = true;
        pointer_down_ = false;
        finger_gone_ = true;
        break;
    default: break;
    }
}

kit::Input SdlInput::Take(bool typing, bool in_place) {
    kit::Input in;
    in.now_ms = SDL_GetTicks();
    if (last_ms_ && in.now_ms > last_ms_) in.dt = std::min(0.1f, static_cast<float>(in.now_ms - last_ms_) / 1000.0f);
    last_ms_ = in.now_ms;

    uint32_t held = 0;
    float stick_x = 0, stick_y = 0, scroll = 0;
    for (int i = 0; i < kPads; ++i) {
        SDL_Gamepad *pad = pads_[static_cast<std::size_t>(i)];
        if (!pad) continue;
        in.pad_present = true;
        const bool east = east_accepts_[static_cast<std::size_t>(i)];
        const uint32_t before = held;
        const auto on = [pad](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
        if (on(SDL_GAMEPAD_BUTTON_DPAD_UP)) held |= Bit(Pad::Up);
        if (on(SDL_GAMEPAD_BUTTON_DPAD_DOWN)) held |= Bit(Pad::Down);
        if (on(SDL_GAMEPAD_BUTTON_DPAD_LEFT)) held |= Bit(Pad::Left);
        if (on(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) held |= Bit(Pad::Right);
        if (on(east ? SDL_GAMEPAD_BUTTON_EAST : SDL_GAMEPAD_BUTTON_SOUTH)) held |= Bit(Pad::Accept);
        if (on(east ? SDL_GAMEPAD_BUTTON_SOUTH : SDL_GAMEPAD_BUTTON_EAST)) held |= Bit(Pad::Back);
        if (on(east ? SDL_GAMEPAD_BUTTON_NORTH : SDL_GAMEPAD_BUTTON_WEST)) held |= Bit(Pad::X);
        if (on(east ? SDL_GAMEPAD_BUTTON_WEST : SDL_GAMEPAD_BUTTON_NORTH)) held |= Bit(Pad::Y);
        if (on(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) held |= Bit(Pad::LB);
        if (on(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) held |= Bit(Pad::RB);
        if (on(SDL_GAMEPAD_BUTTON_START)) held |= Bit(Pad::Start);
        if (on(SDL_GAMEPAD_BUTTON_BACK)) held |= Bit(Pad::Select);
        if (on(SDL_GAMEPAD_BUTTON_LEFT_STICK)) held |= Bit(Pad::L3);
        if ((held & ~before) & ~pad_held_) last_pad_ = i; // a new press on this pad: the glyphs follow it
        const float lx = Axis(pad, SDL_GAMEPAD_AXIS_LEFTX), ly = -Axis(pad, SDL_GAMEPAD_AXIS_LEFTY), ry = -Axis(pad, SDL_GAMEPAD_AXIS_RIGHTY);
        if (lx * lx + ly * ly > stick_x * stick_x + stick_y * stick_y) stick_x = lx, stick_y = ly;
        if (ry * ry > scroll * scroll) scroll = ry;
    }
    const uint32_t pad_pressed = held & ~pad_held_;
    pad_held_ = held;
    if (capture_) { // the press is the capture's: the page under its window gets none
        key_pressed_ = key_held_ = 0;
        keys_.clear(), text_.clear();
        pressed_ = released_ = back_ = pointer_down_ = false, wheel_ = 0;
        released_first_ = held;
        return in;
    }
    released_first_ &= held;
    held &= ~released_first_;
    in.pressed = pad_pressed | key_pressed_;
    in.held = held | key_held_;
    in.from_keyboard = key_pressed_ != 0 && pad_pressed == 0;
    in.stick_x = stick_x, in.stick_y = stick_y;
    in.scroll_y = scroll * scroll > 0.04f ? scroll : 0; // a stick at rest is not exactly 0
    in.keys.swap(keys_);
    in.text.swap(text_);

    in.pointer_valid = pointer_valid_;
    in.pointer_x = x_, in.pointer_y = y_;
    in.pointer_down = pointer_down_;
    in.pointer_pressed = pressed_, in.pointer_released = released_;
    in.pointer_touch = touch_;
    in.pointer_back = back_;
    in.wheel = wheel_;

    key_pressed_ = 0;
    keys_.clear();
    text_.clear();
    pressed_ = released_ = back_ = false;
    wheel_ = 0;
    if (finger_gone_) pointer_valid_ = false, finger_gone_ = false; // this frame had its release; the finger is gone
    if (typing != typing_ || in_place != in_place_) key_held_ = 0; // a key held across the change is not a button
    typing_ = typing;
    in_place_ = in_place;
    return in;
}

namespace {

// A controller's buttons by the names a game's settings give them; the triggers (ZL, ZR) are axes.
constexpr struct {
    const char *name;
    SDL_GamepadButton button;
} kCaptured[] = {{"south", SDL_GAMEPAD_BUTTON_SOUTH},         {"east", SDL_GAMEPAD_BUTTON_EAST},
                 {"west", SDL_GAMEPAD_BUTTON_WEST},           {"north", SDL_GAMEPAD_BUTTON_NORTH},
                 {"lstick", SDL_GAMEPAD_BUTTON_LEFT_STICK},   {"rstick", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
                 {"l", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},     {"r", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
                 {"start", SDL_GAMEPAD_BUTTON_START},         {"back", SDL_GAMEPAD_BUTTON_BACK},
                 {"dpad_left", SDL_GAMEPAD_BUTTON_DPAD_LEFT}, {"dpad_up", SDL_GAMEPAD_BUTTON_DPAD_UP},
                 {"dpad_right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT}, {"dpad_down", SDL_GAMEPAD_BUTTON_DPAD_DOWN}};
constexpr uint32_t kZl = 1u << 30, kZr = 1u << 31;

} // namespace

uint32_t SdlInput::PadButtonsDown() const {
    uint32_t down = 0;
    for (SDL_Gamepad *pad : pads_) {
        if (!pad) continue;
        for (std::size_t i = 0; i < std::size(kCaptured); ++i)
            if (SDL_GetGamepadButton(pad, kCaptured[i].button)) down |= 1u << i;
        if (Axis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 0.5f) down |= kZl;
        if (Axis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 0.5f) down |= kZr;
    }
    return down;
}

void SdlInput::StartCapture(CaptureKind kind) {
    capture_ = kind;
    press_.reset();
    capture_down_ = PadButtonsDown();
}

void SdlInput::StopCapture() {
    capture_.reset();
    press_.reset();
}

void SdlInput::CaptureEvent(const SDL_Event &e) {
    if (press_) return; // the first one is the answer
    const bool key = capture_ == CaptureKind::Key;
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
        if (e.key.scancode == SDL_SCANCODE_ESCAPE) press_ = Press{true, {}};
        else if (const std::string name = KeyName(e.key.scancode); key && !name.empty()) press_ = Press{false, name};
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && key) {
        if (const std::string name = MouseName(e.button.button); !name.empty()) press_ = Press{false, name};
    } else if (e.type == SDL_EVENT_MOUSE_MOTION) { // where the pointer is when the window closes
        x_ = e.motion.x, y_ = e.motion.y;
    }
}

std::optional<IInputCapture::Press> SdlInput::TakePress() {
    if (capture_ == CaptureKind::Pad && !press_) {
        const uint32_t down = PadButtonsDown(), pressed = down & ~capture_down_;
        capture_down_ = down;
        if (pressed & kZl) press_ = Press{false, "zl"};
        else if (pressed & kZr) press_ = Press{false, "zr"};
        for (std::size_t i = 0; i < std::size(kCaptured) && !press_; ++i)
            if (pressed & (1u << i)) press_ = Press{false, kCaptured[i].name};
    }
    return std::exchange(press_, std::nullopt);
}

std::string SdlInput::KeyCharacter(const std::string &name) const {
    const SDL_Keycode code = SDL_GetKeyFromScancode(KeyByName(name), SDL_KMOD_NONE, false);
    if (code <= 0x20 || code == 0x7F || (code & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK))) return {};
    const char *text = SDL_GetKeyName(code); // a letter's name is its capital
    return text ? text : "";
}

core::games::PadLayout SdlInput::ControllerLayout() const {
    return Layout() == kit::FaceLayout::EastAccepts ? core::games::PadLayout::EastAccepts : core::games::PadLayout::SouthAccepts;
}

std::string SdlClipboard::Get() {
    char *text = SDL_GetClipboardText();
    std::string out = text ? text : "";
    SDL_free(text);
    return out;
}

void SdlClipboard::Set(const std::string &text) { SDL_SetClipboardText(text.c_str()); }

int SdlInput::PadInUse() const {
    if (last_pad_ >= 0 && last_pad_ < kPads && pads_[static_cast<std::size_t>(last_pad_)]) return last_pad_;
    for (int i = 0; i < kPads; ++i)
        if (pads_[static_cast<std::size_t>(i)]) return i;
    return -1;
}

kit::PadFamily SdlInput::Family() const {
    const int i = PadInUse();
    return i < 0 ? kit::PadFamily::Generic : kit::PadFamilyFromSdlType(static_cast<int>(SDL_GetGamepadType(pads_[static_cast<std::size_t>(i)])));
}

kit::FaceLayout SdlInput::Layout() const {
    const int i = PadInUse();
    return i >= 0 && east_accepts_[static_cast<std::size_t>(i)] ? kit::FaceLayout::EastAccepts : kit::FaceLayout::SouthAccepts;
}

} // namespace infinity::ui
