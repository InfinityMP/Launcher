#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace infinity::ui {

// What a page may ask of navigation. Requests take effect at the end of the frame, never while a page draws.
class INavigator {
  public:
    virtual ~INavigator() = default;
    // Opens the page registered under this id on top of the current one.
    virtual void Push(std::string_view page_id) = 0;
    // Goes back to the page under the current one (nothing when it is the only one).
    virtual void Pop() = 0;
    // Replaces the whole stack with this page (after sign-in: Home, with nothing to go back to).
    virtual void Reset(std::string_view page_id) = 0;
};

// What a page may ask of the application itself.
class IAppControl {
  public:
    virtual ~IAppControl() = default;
    virtual void RequestQuit() = 0;
    // Ends the launcher and starts it again (a new Identity Provider, an update installed).
    virtual void RequestRestart() = 0;
    // Puts the game library together again (a newer one downloaded, the apps Infinity lists, another online mod chosen), without
    // a restart: done between two frames, while Home is on top and no game, setup or download runs (else when they end). Home
    // opens again, anew. page: asked from another page, which need not wait for Home: this one opens over it.
    virtual void RequestReload(std::string_view page = {}) { (void)page; }
    // Whether it would be done now: no game, setup or download runs. What only a reload completes is asked for only then.
    virtual bool CanReload() const { return true; }
    virtual void ToggleFullscreen() = 0;
    virtual bool IsFullscreen() const = 0;
    virtual bool FullscreenOnly() const = 0; // Game Mode: full screen always, no button to leave it
    // Opens a web page in the system's browser. false when none could open it.
    virtual bool OpenUrl(const std::string &url) = 0;
    // Shows a folder: in the system's file manager, or in the launcher's own explorer where there is none (Steam's
    // Game Mode).
    virtual void OpenFolder(const std::string &folder) = 0;

    // The system's folder or file picker. It answers later: TakePicked(id) gives the path once, after the player
    // chose ("" when they cancelled); nullopt while it is open or when nothing was asked under id.
    // extensions: the files it shows ("nup;nx"); empty: any.
    virtual void PickFolder(const std::string &id, const std::string &title) = 0;
    virtual void PickFile(const std::string &id, const std::string &title, const std::string &extensions, const std::string &beside = {}) = 0; // beside: a file it opens at
    virtual std::optional<std::string> TakePicked(const std::string &id) = 0;
    // A picked path is a copy the launcher made of what was picked in a network share it reads itself (no folder of the
    // share on this machine): it cannot be used where it is (in place), only copied.
    virtual bool IsShareCopy(const std::string & /*path*/) const { return false; }
};

} // namespace infinity::ui
