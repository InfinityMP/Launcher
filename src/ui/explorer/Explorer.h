// The native UI's file explorer (explorer.cpp): a drawer from the right over the dimmed page, with the quick places at
// the left (home, Downloads, Desktop, Documents, the cards and drives with their free space, Steam's libraries), the
// path (Up, a box to type one with the on-screen keyboard, Go, and its steps), the open folder's list (folders first,
// then files, with their date and size), and under it what is asked for, "Open in file manager" and "Use this folder".
// Three modes: browse a folder and what is under it (a mod's files: nothing above it, no places), pick a file (by its
// extensions), pick a folder. Controller first: A opens or picks, B goes back the way the player came and then closes,
// X uses the open folder, Y shows every file, LB / RB jump to the places and to the list, Start opens the folder in the
// system's file manager.
//
// Drawn from a FileSource, so the tests give it a fake disk; explorer_fs.h is the machine's. Nothing here knows a
// window, SDL or the runtime.
//
// Ported from mkw-recomp (runtime/ui/pages/explorer), itself ported from MKWMP (github.com/anarqz/mkwmp, launcher/src/Mkwmp.App/Views/PickerSidebar.xaml,
// ViewModels/PickerViewModel.cs and launcher/src/Mkwmp.Core/Files/FileBrowser.cs, commit 77bbef6), released under MIT
// in this repo by its author. Changed here: the listing is the source's, made when a folder opens (not off the
// window's thread), Wine's Z:\ paths are not translated, and the browse mode is new.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/shares/ShareAddress.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// A line of a folder's listing.
struct FsEntry {
    std::string name, path;
    bool folder = false, link = false, hidden = false;
    long long size = -1;  // a file's bytes
    long long mtime = 0;  // the last write, seconds since 1970 UTC; 0 unknown
    std::string detail;   // a drive's line in "This computer": its free space, across both columns
    bool dimmed = false;  // shown only with "show all": cannot be picked here
    bool match = false;   // a file the request takes
};

enum class PlaceKind : uint8_t { Home, Downloads, Desktop, Documents, Steam, Removable, Drive, Network, Mount, Root, Computer, AddShare };

// A quick place. Computer (every drive) and AddShare (connect to a network share) are the explorer's own, at the end;
// their path is "". A Network place's path may be an address to connect to ("smb://nas/games") rather than a folder.
struct FsPlace {
    PlaceKind kind = PlaceKind::Home;
    std::string path, name; // name: a drive's or a card's label, a share's name
    std::string detail;     // under the name: a share's server, a mapped drive's share
    long long free = -1;    // bytes free; below 0 unknown
    std::string address;    // a share's address (\\nas\games, smb://nas/games): its form edits it
};

struct FsListing {
    enum Problem : uint8_t { None, Missing, Denied, Unreadable } problem = None;
    std::string path;
    std::vector<FsEntry> entries;
    bool truncated = false; // the folder holds more than was read
};

// What connecting to a network share came to.
struct ShareResult {
    enum Status : uint8_t { Ok, NeedsLogin, WrongLogin, NoShare, Unreachable, TimedOut, NoWay, Failed } status = Failed;
    std::string path;    // Ok: the folder to list (a UNC path on Windows, a mount on Linux, or the share's smb:// address)
    std::string detail;  // the system's words
    bool remote = false; // Ok: no folder on this machine (the launcher's own client reads it: what is picked is copied)
};

// What copying a remote file or folder here came to.
struct CopyResult {
    bool ok = false, cancelled = false;
    std::string path;   // ok: the copy here
    std::string detail; // why not
};

// "\\server\share", "//server/share" or "smb://server/share" (a server alone too): a network address, not a folder.
bool IsNetworkAddress(const std::string &text);

// The machine's side, or a fake one.
class FileSource {
  public:
    virtual ~FileSource() = default;
    virtual std::vector<FsPlace> Places() = 0;
    virtual FsListing List(const std::string &folder) = 0;
    // -1 missing, 0 a file, 1 a folder
    virtual int Kind(const std::string &path) = 0;
    // The system's file manager is there to open a folder in (not in Steam's Gaming Mode).
    virtual bool CanOpenExternally() { return false; }
    virtual void OpenExternally(const std::string & /*folder*/) {}

    // ---- network shares (SMB). Opening one may take long (a server that is gone answers late): the explorer calls
    // OpenShare / OpenKnownShare off the window's thread.
    virtual bool Networked() { return false; }
    // Connects with the form's fields (and remembers the share, or forgets it, as the form says).
    virtual ShareResult OpenShare(const core::shares::ShareForm & /*form*/) { return {}; }
    // Connects to an address with what is known of it (the remembered login, this session's, else as a guest).
    virtual ShareResult OpenKnownShare(const std::string & /*address*/) { return {}; }
    // The form for an address: what is remembered of it (never its password), or what the address says.
    virtual std::optional<core::shares::ShareForm> ShareFormFor(const std::string & /*address*/) { return std::nullopt; }
    virtual bool ShareRemembered(const std::string & /*address*/) { return false; }
    // A password is kept for it: the form's empty password field keeps it.
    virtual bool SharePasswordKept(const std::string & /*address*/) { return false; }
    virtual void ForgetShare(const std::string & /*address*/) {}
    // Passwords outlive the launcher (the system's secret store); false: kept until it closes.
    virtual bool SharePasswordsLast() { return false; }
    // A port other than SMB's can be given.
    virtual bool SharePortSettable() { return true; }
    // A path that is no file of this machine (a share only the launcher's own client reads): copied here before use.
    virtual bool IsRemote(const std::string & /*path*/) { return false; }
    // Copies it (a file, or a folder with all in it) to a folder of the launcher's. Long: off the window's thread.
    // progress: bytes done of the whole; false stops it.
    virtual CopyResult CopyHere(const std::string & /*path*/, const std::function<bool(uint64_t, uint64_t)> & /*progress*/) { return {}; }
};

enum class ExplorerMode : uint8_t { Browse, PickFile, PickFolder };

struct ExplorerRequest {
    ExplorerMode mode = ExplorerMode::PickFolder;
    std::string purpose;            // the last folder is remembered under it (ExplorerState.last)
    std::string title, icon = "folder";
    std::string caption;            // under the list: what is asked for (PickFile, none: the file's extensions)
    std::vector<std::string> exts;  // PickFile: the extensions taken ("zip"), letter case aside; empty: any file
    std::string root;               // Browse: the folder shown; nothing above it can be opened, the places are hidden
    std::string start;              // where to open (a file: its folder); else the purpose's last folder, else Downloads
};

// The explorer's words (the glue takes them from the runtime's catalog). %s / %d as the catalog's texts.
struct ExplorerText {
    std::string up = "Up", go = "Go", path_title = "Go to a folder", places = "Places";
    std::string name = "Name", modified = "Modified", size = "Size";
    std::string use_folder = "Use this folder", open_system = "Open in file manager", close = "Close";
    std::string empty = "Nothing to choose in this folder", empty_folder = "This folder is empty";
    std::string empty_hidden = "%d items are hidden: Y shows them";
    std::string denied = "You do not have permission to open this folder", missing = "This folder is not there any more";
    std::string unreadable = "This folder cannot be read", not_found = "Not found: %s";
    std::string truncated = "Only the first %d items are shown", folder_only = "Pick a folder: open it, then use this folder";
    std::string file_only = "Choose the %s file: open the folder it is in, then select it";
    std::string home = "Home", downloads = "Downloads", desktop = "Desktop", documents = "Documents";
    std::string steam = "Steam library", root = "File system", computer = "This computer";
    std::string drive = "Drive %s", removable = "Removable drive", network = "Network drive %s", free = "%s free";
    std::string hint_places = "Places", hint_list = "List", hint_all = "Show all", hint_fewer = "Show fewer";
    std::string hint_use = "Use folder", hint_system = "File manager";
    // the share's form
    std::string share = "Connect to a share", share_title = "Connect to a network share", share_edit = "Edit share";
    std::string share_intro = "Type the server's name or IP address, or paste a whole address: \\\\server\\share\\folder or smb://user@server/share.";
    std::string share_server = "Server", share_server_hint = "Name or IP address";
    std::string share_share = "Share", share_share_hint = "Empty: list the server's shares";
    std::string share_folder = "Folder in the share", share_optional = "Optional";
    std::string share_auth = "Needs a user name and password", share_guest = "Off: connects as a guest, without a password";
    std::string share_user = "User name", share_password = "Password", share_password_kept = "Saved: leave empty to keep it";
    std::string share_domain = "Domain or workgroup", share_advanced = "Advanced", share_port = "Port";
    std::string share_remember = "Remember this share";
    std::string share_remember_lasting = "The password is kept in this computer's protected store, never in a plain file.";
    std::string share_remember_session = "The address and user name are kept. On this system the password is kept only until Infinity closes.";
    std::string share_connect = "Connect", share_forget = "Forget this share", share_cancel = "Cancel";
    std::string share_connecting = "Connecting to %s…";
    // what stops the form, and what a connection came to
    std::string share_no_server = "Type the server's name or IP address", share_bad_server = "That is not a server's name or IP address";
    std::string share_bad_port = "The port is a number from 1 to 65535", share_no_user = "Type the user name, or switch the login off to connect as a guest";
    std::string share_bad_share = "A share's name has no \\ or / in it";
    std::string share_needs_login = "This share needs a user name and password", share_denied = "The share did not take that user name and password";
    std::string share_not_found = "The server has no share or folder %s", share_unreachable = "The server %s does not answer: check its name or address, and that it is on";
    std::string share_timeout = "The server %s took too long to answer", share_no_way = "This system has no way to open network shares";
    std::string share_failed = "Could not connect: %s";
    // a share only the launcher's own client reads
    std::string share_remote = "Infinity reads this share itself: what you choose in it is copied to this computer first.";
    std::string share_copying = "Copying from the share: %s", share_copy_failed = "Could not copy from the share: %s";
};

struct ExplorerState {
    bool open = false;
    ExplorerRequest req;
    std::string path;                // the open folder ("": every drive)
    std::vector<std::string> back;   // the folders B goes back to
    FsListing listing;
    std::vector<FsEntry> lines;      // what the list shows of it: folders, then files, each by name
    int hidden = 0;                  // entries not shown (hidden ones; files the request does not take)
    bool listed = false;             // the first listing was made
    std::vector<FsPlace> places;
    bool show_all = false;
    std::string note;                // under the list: the caption, or why something cannot be done
    int note_tone = 0;               // 0 plain, 1 good, 2 bad
    std::string focus_path;          // the line to put the focus on once the listing is drawn
    bool focus_pending = false;
    std::string focus_zone;          // "places" / "list" / "use": LB, RB
    std::vector<std::pair<std::string, std::string>> last; // purpose -> the last folder picked in
    // a network share being connected to, off the window's thread
    struct Connecting;
    std::shared_ptr<Connecting> connecting;
    // the form that connects to a share (a new one, or one the player edits)
    struct ShareFormState {
        bool open = false;
        core::shares::ShareForm form;
        std::string editing;        // the remembered share's address being edited ("": a new one)
        bool password_kept = false; // a password is kept for it: an empty field keeps it
        bool advanced = false;      // the port's row shown
        std::string error;          // why it did not connect, or what stops it
        bool busy = false;          // connecting
        float height = 0;           // its content's, as last drawn
    } share_form;
    // what was picked in a remote share, being copied here first (off the window's thread)
    struct Copying;
    std::shared_ptr<Copying> copying;
};

// What a frame of the explorer did.
struct ExplorerOut {
    bool closed = false;    // it went (picked or not)
    bool picked = false;
    std::string path;       // what was picked
    bool copied = false;    // path is a copy, made here, of what was picked in a remote share
    bool back_used = false; // this frame's Back was the explorer's (the page tells the shell)
    std::vector<kit::Hint> hints;
};

// Opens the explorer for a request; its first listing is made in its first frame.
void ExplorerOpen(ExplorerState &st, const ExplorerRequest &req);
// One frame of the open explorer over the page: a layer from the right, down to `bottom` (the hint bar's top).
ExplorerOut explorer_view(kit::Ui &ui, ExplorerState &st, FileSource &src, const ExplorerText &text, float bottom);

// ---- the path rules the explorer goes by (Windows "C:\a\b" and Unix "/a/b" alike, whatever the machine)
bool PathIsRoot(const std::string &path);
// "\\nas" or "smb://nas": a server alone, whose shares are listed (its parent is "", a share's root's parent is it)
bool IsServer(const std::string &path);
// The folder above; "" above a root.
std::string PathParent(const std::string &path);
std::string PathJoin(const std::string &dir, const std::string &name);
// The last step ("C:" for "C:\", "/" for "/").
std::string PathName(const std::string &path);
// path is folder or under it (a Windows path's letter case aside).
bool PathUnder(const std::string &path, const std::string &folder);
// Names as people count them: "track2" before "track10", letters without their case.
bool NaturalLess(const std::string &a, const std::string &b);
// "12.3 MB", "340 KB", "12 B" (1000 to a kilobyte, as the file managers count).
std::string FsSizeText(long long bytes);
// "2026-11-21" in the machine's time zone; "" for 0.
std::string FsDateText(long long mtime);

} // namespace infinity::ui
