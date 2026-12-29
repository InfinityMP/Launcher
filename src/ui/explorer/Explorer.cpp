// The native UI's file explorer (explorer.h): a drawer from the right, after MKWMP's picker (PickerSidebar.xaml): the
// header (the icon, what is being chosen, the close button), the path row (Up, the path's box, Go) and its steps, the
// places at the left and the open folder's list at the right, the footer (what is asked for or why a choice cannot be
// taken, "Open in file manager", "Use this folder").
//
// Ported from mkw-recomp (runtime/ui/pages/explorer), itself ported from MKWMP (github.com/anarqz/mkwmp, launcher/src/Mkwmp.App/Views/PickerSidebar.xaml,
// ViewModels/PickerViewModel.cs and launcher/src/Mkwmp.Core/Files/FileBrowser.cs, commit 77bbef6), released under MIT
// in this repo by its author.
#include "ui/explorer/Explorer.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <future>
#include <thread>

#include "ui/explorer/ShareFormView.h"

using namespace kit;

namespace infinity::ui {

// ================================================================ paths
namespace {

bool IsSep(char c) { return c == '/' || c == '\\'; }

// "C:" or "C:\..." (a drive letter)
bool HasDrive(const std::string &p) { return p.size() >= 2 && p[1] == ':' && std::isalpha(static_cast<unsigned char>(p[0])); }

bool WindowsPath(const std::string &p) { return HasDrive(p) || p.find('\\') != std::string::npos; }

char SepOf(const std::string &p) { return WindowsPath(p) ? '\\' : '/'; }

// No separator at the end, a root aside ("C:\", "/").
std::string Trim(std::string p) {
    while (p.size() > 1 && IsSep(p.back()) && !(HasDrive(p) && p.size() == 3)) p.pop_back();
    if (HasDrive(p) && p.size() == 2) p += '\\';
    return p;
}

std::string Lower(const std::string &s) {
    std::string out = s;
    for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The format's first %s or %d given arg (a translation that lost it keeps its words).
std::string Fill(const std::string &fmt, const std::string &arg) {
    size_t at = fmt.find("%s");
    if (at == std::string::npos) at = fmt.find("%d");
    if (at == std::string::npos) return fmt;
    return fmt.substr(0, at) + arg + fmt.substr(at + 2);
}

} // namespace

bool IsNetworkAddress(const std::string &text) {
    if (text.size() > 2 && ((text[0] == '\\' && text[1] == '\\') || (text[0] == '/' && text[1] == '/'))) return std::isalnum(static_cast<unsigned char>(text[2])) != 0;
    return Lower(text.substr(0, 6)) == "smb://";
}

struct ExplorerState::Connecting {
    std::string address;      // what is connected to (the form's share, or a place's address)
    std::string server;       // its server, for the words
    bool from_form = false;   // the form's Connect: its answer goes to the form
    std::future<ShareResult> result;
};

struct ExplorerState::Copying {
    std::string path; // the remote file or folder
    bool folder = false;
    std::atomic<uint64_t> done{0}, total{0};
    std::atomic<bool> cancel{false};
    std::future<CopyResult> result;
};

bool IsServer(const std::string &path) {
    if (!IsNetworkAddress(path)) return false;
    const std::string rest = Lower(path.substr(0, 6)) == "smb://" ? path.substr(6) : path.substr(2);
    return std::none_of(rest.begin(), rest.end(), IsSep);
}

bool PathIsRoot(const std::string &path) {
    const std::string p = Trim(path);
    return p == "/" || (HasDrive(p) && p.size() == 3) || (p.size() > 2 && p[0] == '\\' && p[1] == '\\' && std::count(p.begin() + 2, p.end(), '\\') <= 1) ||
           IsServer(p);
}

std::string PathParent(const std::string &path) {
    const std::string p = Trim(path);
    if (IsServer(p)) return "";
    // a share's root: its server, whose shares are listed
    if (p.size() > 2 && p[0] == '\\' && p[1] == '\\' && std::count(p.begin() + 2, p.end(), '\\') == 1) return p.substr(0, p.find('\\', 2));
    if (p.empty() || PathIsRoot(p)) return "";
    size_t at = p.size();
    while (at > 0 && !IsSep(p[at - 1])) at--;
    if (at == 0) return "";
    std::string parent = p.substr(0, at - 1);
    if (parent.empty()) return "/";
    return Trim(parent);
}

std::string PathJoin(const std::string &dir, const std::string &name) {
    if (dir.empty()) return name;
    const std::string d = Trim(dir);
    return IsSep(d.back()) ? d + name : d + SepOf(d) + name;
}

std::string PathName(const std::string &path) {
    const std::string p = Trim(path);
    if (p == "/") return "/";
    if (HasDrive(p) && p.size() == 3) return p.substr(0, 2);
    size_t at = p.size();
    while (at > 0 && !IsSep(p[at - 1])) at--;
    return p.substr(at);
}

bool PathUnder(const std::string &path, const std::string &folder) {
    if (folder.empty()) return false;
    std::string a = Trim(path), b = Trim(folder);
    if (WindowsPath(a) || WindowsPath(b)) {
        a = Lower(a), b = Lower(b);
        std::replace(a.begin(), a.end(), '/', '\\');
        std::replace(b.begin(), b.end(), '/', '\\');
    }
    if (a.compare(0, b.size(), b) != 0) return false;
    return a.size() == b.size() || IsSep(b.back()) || IsSep(a[b.size()]);
}

bool NaturalLess(const std::string &x, const std::string &y) {
    size_t a = 0, b = 0;
    while (a < x.size() && b < y.size()) {
        const bool da = std::isdigit(static_cast<unsigned char>(x[a])) != 0, db = std::isdigit(static_cast<unsigned char>(y[b])) != 0;
        if (da && db) { // a number against a number: by its value
            size_t ea = a, eb = b;
            while (ea < x.size() && std::isdigit(static_cast<unsigned char>(x[ea]))) ea++;
            while (eb < y.size() && std::isdigit(static_cast<unsigned char>(y[eb]))) eb++;
            size_t sa = a, sb = b;
            while (sa + 1 < ea && x[sa] == '0') sa++;
            while (sb + 1 < eb && y[sb] == '0') sb++;
            if (ea - sa != eb - sb) return ea - sa < eb - sb;
            const int c = x.compare(sa, ea - sa, y, sb, eb - sb);
            if (c != 0) return c < 0;
            a = ea, b = eb;
            continue;
        }
        const int ca = std::tolower(static_cast<unsigned char>(x[a])), cb = std::tolower(static_cast<unsigned char>(y[b]));
        if (ca != cb) return ca < cb;
        a++, b++;
    }
    if (a < x.size() || b < y.size()) return b < y.size();
    return x < y; // equal but for case: a stable order
}

std::string FsSizeText(long long bytes) {
    char out[32];
    if (bytes < 0) return "";
    if (bytes < 1000) snprintf(out, sizeof out, "%lld B", bytes);
    else if (bytes < 1000000) snprintf(out, sizeof out, "%lld KB", (bytes + 999) / 1000);
    else if (bytes < 1000000000) snprintf(out, sizeof out, "%.1f MB", static_cast<double>(bytes) / 1e6);
    else snprintf(out, sizeof out, "%.1f GB", static_cast<double>(bytes) / 1e9);
    return out;
}

std::string FsDateText(long long mtime) {
    if (mtime <= 0) return "";
    const time_t t = static_cast<time_t>(mtime);
    struct tm tm;
#ifdef _WIN32
    if (localtime_s(&tm, &t)) return "";
#else
    if (!localtime_r(&t, &tm)) return "";
#endif
    char out[32];
    strftime(out, sizeof out, "%Y-%m-%d", &tm);
    return out;
}

// ================================================================ the explorer
namespace {

const char *const kLayer = "explorer";
constexpr float kWidth = 1180, kPlaces = 380, kRow = 68, kRowGap = 4, kPlaceRow = 70, kFooter = 112;
constexpr float kModCol = 144, kSizeCol = 108;

enum class Why : uint8_t { Open, Enter, Typed, Back, Refresh };

bool HasExt(const std::string &name, const std::vector<std::string> &exts) {
    if (exts.empty()) return true;
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    const std::string ext = Lower(name.substr(dot + 1));
    for (const std::string &e : exts)
        if (Lower(e) == ext) return true;
    return false;
}

std::string PlaceLabel(const FsPlace &p, const ExplorerText &text) {
    switch (p.kind) {
    case PlaceKind::Home: return text.home;
    case PlaceKind::Downloads: return text.downloads;
    case PlaceKind::Desktop: return text.desktop;
    case PlaceKind::Documents: return text.documents;
    case PlaceKind::Steam: return text.steam;
    case PlaceKind::Root: return text.root;
    case PlaceKind::Computer: return text.computer;
    case PlaceKind::AddShare: return text.share;
    case PlaceKind::Mount: return p.name.empty() ? PathName(p.path) : p.name;
    case PlaceKind::Network: return p.name.empty() ? Fill(text.network, PathName(p.path)) : p.name;
    case PlaceKind::Removable:
        if (!HasDrive(p.path)) return p.name.empty() ? text.removable : p.name;
        [[fallthrough]];
    case PlaceKind::Drive: return p.name.empty() ? Fill(text.drive, PathName(p.path)) : p.name + " (" + PathName(p.path) + ")";
    }
    return p.name;
}

// The second line of a place: its free space, or which library it is.
std::string PlaceDetail(const FsPlace &p, const ExplorerText &text) {
    if (!p.detail.empty()) return p.detail;
    if (p.kind == PlaceKind::Steam) {
        std::string lib = p.path; // ".../steamapps/common": the library's own folder
        for (int i = 0; i < 2; ++i) {
            const std::string leaf = Lower(PathName(lib));
            if (leaf == "common" || leaf == "steamapps") lib = PathParent(lib);
        }
        return lib.size() > 26 ? "\xE2\x80\xA6" + lib.substr(lib.size() - 24) : lib;
    }
    if (p.free >= 0) return Fill(text.free, FsSizeText(p.free));
    if (p.kind == PlaceKind::Removable) return text.removable;
    return "";
}

const char *PlaceIcon(PlaceKind k) {
    switch (k) {
    case PlaceKind::Home: return "home";
    case PlaceKind::Downloads: return "download";
    case PlaceKind::Desktop: return "monitor";
    case PlaceKind::Documents: return "file";
    case PlaceKind::Steam: return "library";
    case PlaceKind::Removable: return "card";
    case PlaceKind::Network: return "globe";
    case PlaceKind::Computer: return "computer";
    case PlaceKind::AddShare: return "plus";
    default: return "drive";
    }
}

const char *FileIcon(const FsEntry &e, bool drive) {
    if (drive) return "drive";
    if (e.folder) return "folder";
    const size_t dot = e.name.rfind('.');
    const std::string ext = dot == std::string::npos ? "" : Lower(e.name.substr(dot + 1));
    if (ext == "zip" || ext == "rar" || ext == "7z" || ext == "nup" || ext == "nx" || ext == "nsp" || ext == "xci") return "package";
    if (ext == "exe" || ext == "dll" || ext == "so" || ext == "dylib" || ext == "appimage" || ext == "sh") return "program";
    return "file";
}

ButtonSpec Small(const std::string &id, const std::string &label, ButtonKind kind, float height, float pad, float em) {
    ButtonSpec b;
    b.id = id, b.label = label, b.kind = kind;
    b.height = height, b.pad = pad, b.em = em, b.min_width = 0;
    return b;
}

struct Explorer {
    Ui &ui;
    ExplorerState &st;
    FileSource &src;
    const ExplorerText &text;
    ExplorerOut out;
    bool editable_focused = false; // a share's place has the focus: Select edits it

    bool Browse() const { return st.req.mode == ExplorerMode::Browse; }
    bool ShowPlaces() const { return !Browse(); }
    bool CanUp() const {
        if (st.path.empty()) return false;
        if (Browse()) return !PathUnder(st.req.root, st.path);
        return true;
    }

    void Note(const std::string &t, int tone) { st.note = t, st.note_tone = tone; }

    // What the list shows of the listing: hidden entries and files the request does not take only with show_all
    // (dimmed when they cannot be picked), folders first, each group by name.
    void Lines() {
        st.lines.clear();
        st.hidden = 0;
        std::vector<FsEntry> folders, files;
        const bool drives = st.path.empty();
        for (FsEntry e : st.listing.entries) {
            e.match = !e.folder && st.req.mode == ExplorerMode::PickFile && HasExt(e.name, st.req.exts);
            const bool wanted = e.folder || st.req.mode == ExplorerMode::Browse || e.match;
            if ((e.hidden || !wanted) && !st.show_all && !drives) {
                st.hidden++;
                continue;
            }
            e.dimmed = !e.folder && !e.match && st.req.mode != ExplorerMode::Browse;
            (e.folder ? folders : files).push_back(std::move(e));
        }
        auto by_name = [](const FsEntry &a, const FsEntry &b) { return NaturalLess(a.name, b.name); };
        if (!drives) std::sort(folders.begin(), folders.end(), by_name);
        std::sort(files.begin(), files.end(), by_name);
        st.lines = std::move(folders);
        st.lines.insert(st.lines.end(), files.begin(), files.end());
    }

    // "": every drive, card and mount, as lines
    FsListing Drives() {
        FsListing l;
        for (const FsPlace &p : st.places) {
            if (p.kind != PlaceKind::Drive && p.kind != PlaceKind::Removable && p.kind != PlaceKind::Network && p.kind != PlaceKind::Mount && p.kind != PlaceKind::Root) continue;
            FsEntry e;
            e.name = PlaceLabel(p, text), e.path = p.path, e.folder = true;
            e.detail = p.free >= 0 ? Fill(text.free, FsSizeText(p.free)) : "";
            l.entries.push_back(std::move(e));
        }
        return l;
    }

    // Lists a folder and shows it. A folder that is gone: at the start or on the way back, the nearest one still there
    // is shown; opened or typed, the explorer stays where it is and says so.
    void Show(std::string path, Why why, const std::string &focus = "") {
        path = path.empty() ? path : Trim(path);
        if (Browse() && !PathUnder(path, st.req.root)) {
            if (why == Why::Enter || why == Why::Typed) return Note(Fill(text.not_found, path), 2);
            path = st.req.root;
        }
        if (why == Why::Open || why == Why::Refresh) st.places = src.Places();
        FsListing l = path.empty() ? Drives() : src.List(path);
        if (l.problem == FsListing::Missing && why != Why::Enter && why != Why::Typed) {
            while (l.problem == FsListing::Missing && !path.empty() && !(Browse() && PathUnder(st.req.root, path))) {
                path = PathParent(path);
                l = path.empty() ? Drives() : src.List(path);
            }
        }
        if (l.problem == FsListing::Missing && st.listed) return Note(Fill(text.not_found, path), 2);
        // a share (or a server) whose login ran out, or was never given: the form asks for one, then opens it
        if (l.problem == FsListing::Denied && src.Networked() && IsNetworkAddress(path) && !src.IsRemote(path) && (why == Why::Enter || why == Why::Typed))
            return OpenForm(path, text.share_needs_login);
        if ((why == Why::Enter || why == Why::Typed) && st.listed && Lower(path) != Lower(st.path)) st.back.push_back(st.path);
        l.path = path;
        st.path = path;
        st.listing = std::move(l);
        st.listed = true;
        Lines();
        if (st.listing.truncated) Note(Fill(text.truncated, std::to_string(st.lines.size())), 0);
        else if (src.IsRemote(path)) Note(Caption().empty() ? text.share_remote : Caption() + " " + text.share_remote, 0);
        else Note(Caption(), 0);
        st.focus_path = focus;
        st.focus_pending = true;
    }

    // What was picked; in a remote share it is copied here first (the explorer stays up meanwhile, with its progress).
    void Pick(const std::string &path, bool folder) {
        if (st.copying) return;
        if (src.IsRemote(path)) return StartCopy(path, folder);
        Picked(path, folder, path);
    }

    // shown: what the player chose (the purpose's last folder is where it was); path: what the page gets
    void Picked(const std::string &shown, bool folder, const std::string &path) {
        const std::string where = folder ? shown : PathParent(shown);
        bool found = false;
        for (auto &l : st.last)
            if (l.first == st.req.purpose) l.second = where, found = true;
        if (!found && !st.req.purpose.empty()) st.last.emplace_back(st.req.purpose, where);
        out.picked = true, out.closed = true, out.path = path, out.copied = shown != path;
        st.open = false;
    }

    void Close() {
        if (st.copying) { // a copy under way stops first (its answer closes nothing)
            st.copying->cancel = true;
            return;
        }
        out.closed = true;
        st.open = false;
    }

    // ---- a remote share's file or folder, copied here off the window's thread
    void StartCopy(const std::string &path, bool folder) {
        auto job = std::make_shared<ExplorerState::Copying>();
        job->path = path, job->folder = folder;
        FileSource *source = &src;
        ExplorerState::Copying *raw = job.get();
        job->result = std::async(std::launch::async, [source, path, raw] {
            return source->CopyHere(path, [raw](uint64_t done, uint64_t total) {
                raw->done = done, raw->total = total;
                return !raw->cancel.load();
            });
        });
        st.copying = std::move(job);
        Note(Fill(text.share_copying, PathName(path)), 0);
    }

    void PollCopy() {
        if (!st.copying || st.copying->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const auto job = std::move(st.copying);
        const CopyResult r = job->result.get();
        if (r.ok) return Picked(job->path, job->folder, r.path);
        if (r.cancelled) return Note(Caption(), 0);
        Note(Fill(text.share_copy_failed, r.detail.empty() ? PathName(job->path) : r.detail), 2);
    }

    // What is asked for; a file without words of its own: its extensions, and that a file is picked, not a folder
    std::string Caption() const {
        if (!st.req.caption.empty() || st.req.mode != ExplorerMode::PickFile || st.req.exts.empty()) return st.req.caption;
        std::string exts;
        for (const std::string &e : st.req.exts) exts += (exts.empty() ? "." : " / .") + e;
        return Fill(text.file_only, exts);
    }

    void Activate(const FsEntry &e) {
        // a server's share, or one in "This computer": connected first (on Linux, mounted)
        if (e.folder && src.Networked() && IsNetworkAddress(e.path) && (st.path.empty() || IsServer(st.path))) return ConnectKnown(e.path);
        if (e.folder) return Show(e.path, Why::Enter);
        if (st.req.mode == ExplorerMode::PickFolder) return Note(text.folder_only, 2);
        if (st.req.mode == ExplorerMode::PickFile && e.match) Pick(e.path, false);
    }

    // ---- network shares: connected off the window's thread; the list (or the form) waits with a note meanwhile
    // A place's or a typed address, with what is known of it (its remembered login, else as a guest).
    void ConnectKnown(const std::string &address) {
        if (st.connecting) return;
        auto job = std::make_shared<ExplorerState::Connecting>();
        job->address = address;
        const auto a = core::shares::ParseShareAddress(address);
        job->server = a ? a->server : address;
        FileSource *source = &src;
        job->result = std::async(std::launch::async, [source, address] { return source->OpenKnownShare(address); });
        st.connecting = std::move(job);
        Note(Fill(text.share_connecting, address), 0);
    }

    // The form's Connect: what stops it is said in it; else it connects (the form stays up, busy, till the answer).
    void ConnectForm() {
        auto &f = st.share_form;
        if (st.connecting || f.busy) return;
        if (core::shares::SpreadAddress(f.form) && !f.form.port.empty()) f.advanced = true;
        const core::shares::FormProblem problem = core::shares::CheckForm(f.form);
        if (problem != core::shares::FormProblem::None) {
            f.error = ShareFormProblemText(problem, text);
            return;
        }
        const core::shares::ShareAddress a = core::shares::FormAddress(f.form);
        auto job = std::make_shared<ExplorerState::Connecting>();
        job->address = a.share.empty() ? a.server : a.server + "/" + a.share + (a.folder.empty() ? "" : "/" + a.folder);
        job->server = a.server;
        job->from_form = true;
        FileSource *source = &src;
        const core::shares::ShareForm form = f.form;
        job->result = std::async(std::launch::async, [source, form] { return source->OpenShare(form); });
        st.connecting = std::move(job);
        f.busy = true, f.error.clear();
    }

    // The form, for a new share (address "") or for one known by its address; error: why it is up.
    void OpenForm(const std::string &address, const std::string &error) {
        auto &f = st.share_form;
        f = ExplorerState::ShareFormState();
        f.open = true;
        if (!address.empty()) {
            if (const auto form = src.ShareFormFor(address)) f.form = *form;
            if (src.ShareRemembered(address)) f.editing = address;
            f.password_kept = src.SharePasswordKept(address);
        }
        if (!error.empty()) f.form.auth = true; // it is up for a login
        f.advanced = !f.form.port.empty();
        f.error = error;
    }

    // What a connection came to, in words.
    std::string ResultText(const ShareResult &r, const ExplorerState::Connecting &job) const {
        switch (r.status) {
        case ShareResult::Ok: return "";
        case ShareResult::NeedsLogin: return text.share_needs_login;
        case ShareResult::WrongLogin: return text.share_denied;
        case ShareResult::NoShare: return Fill(text.share_not_found, job.address);
        case ShareResult::Unreachable: return Fill(text.share_unreachable, job.server);
        case ShareResult::TimedOut: return Fill(text.share_timeout, job.server);
        case ShareResult::NoWay: return text.share_no_way;
        case ShareResult::Failed: return Fill(text.share_failed, r.detail.empty() ? job.address : r.detail);
        }
        return "";
    }

    // The answer of a connection: the share's folder shown, or why not (in the form when it asked).
    void PollShares() {
        if (!st.connecting || st.connecting->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        const auto job = std::move(st.connecting);
        const ShareResult r = job->result.get();
        auto &f = st.share_form;
        if (job->from_form) f.busy = false;
        if (r.status == ShareResult::Ok) {
            f.open = false;
            st.places = src.Places(); // the share is one of them now
            Show(r.path, Why::Typed);
            return;
        }
        const std::string why = ResultText(r, *job);
        if (job->from_form && f.open) {
            f.error = why;
            if (r.status == ShareResult::NeedsLogin) f.form.auth = true;
            return;
        }
        if (r.status == ShareResult::NeedsLogin || r.status == ShareResult::WrongLogin) return OpenForm(job->address, why);
        Note(why, 2);
    }

    void ForgetShare() {
        auto &f = st.share_form;
        if (f.editing.empty()) return;
        src.ForgetShare(f.editing);
        f.open = false;
        st.places = src.Places();
        Note(Caption(), 0);
    }

    void Up() {
        if (!CanUp()) return;
        Show(PathParent(st.path), Why::Enter, st.path);
    }

    void Back() {
        out.back_used = true;
        if (st.back.empty()) return Close();
        const std::string before = st.back.back(), from = st.path;
        st.back.pop_back();
        Show(before, Why::Back, from);
    }

    // What the player typed: quotes and file:// taken off, "~" the home folder, "D:" its root, a name alone looked
    // for in the open folder.
    void Go(std::string typed) {
        while (!typed.empty() && (typed.front() == ' ' || typed.front() == '"' || typed.front() == '\'')) typed.erase(typed.begin());
        while (!typed.empty() && (typed.back() == ' ' || typed.back() == '"' || typed.back() == '\'')) typed.pop_back();
        if (typed.empty()) return;
        if (typed.rfind("file://", 0) == 0) typed = typed.substr(7);
        if (src.Networked() && IsNetworkAddress(typed) && !src.IsRemote(typed)) return ConnectKnown(typed);
        if (typed == "~" || typed.rfind("~/", 0) == 0) {
            for (const FsPlace &p : st.places)
                if (p.kind == PlaceKind::Home) {
                    typed = typed.size() > 2 ? PathJoin(p.path, typed.substr(2)) : p.path;
                    break;
                }
        }
        const bool absolute = IsSep(typed[0]) || HasDrive(typed) || IsNetworkAddress(typed);
        if (!absolute) {
            if (st.path.empty()) return Note(Fill(text.not_found, typed), 2);
            typed = PathJoin(st.path, typed);
        }
        typed = Trim(typed);
        const int kind = src.Kind(typed);
        if (kind < 0) return Note(Fill(text.not_found, typed), 2);
        if (kind == 1) return Show(typed, Why::Typed);
        Show(PathParent(typed), Why::Typed, typed);
        if (st.req.mode == ExplorerMode::PickFolder) return Note(text.folder_only, 2);
        if (st.req.mode == ExplorerMode::PickFile && HasExt(typed, st.req.exts)) Pick(typed, false);
    }

    // ---- drawing
    void Header(const Rect &body) {
        const Palette &p = ui.theme.pal;
        const float header = ui.theme.m.header;
        ui.Icon(st.req.icon, body.x0 + 52, (header - 48) / 2 + 5, 48, p.text, 1.8f);
        ui.TextFit(Weight::Regular, ui.theme.type.title, body.x0 + 52 + 48 + 18, (header - ui.theme.type.title * kLine) / 2 + 5, p.text, st.req.title,
                   body.W() - 52 - 48 - 18 - 140);
        const Rect x{body.x1 - 44 - 62, (header - 62) / 2 + 5, body.x1 - 44, (header + 62) / 2 + 5};
        ui.HoverFill("ex.close", x.x0, x.y0, x.x1, x.y1, 31);
        if (ui.Focused("ex.close")) ui.FocusRing(x.x0, x.y0, x.x1, x.y1, 31, p.focus_fill, ui.theme.m.ring);
        ui.Icon("close", x.x0 + 14, x.y0 + 14, 34, p.text_muted, 2.0f);
        if (ui.Stop("ex.close", x).activated) Close();
        ui.RectFill(body.x0 + 44, header - ui.theme.m.rule, body.x1 - 44, header, p.rule);
    }

    // Up, the path's box (A types one), Go; under them the path's steps. Its bottom.
    float PathRow(const Rect &body) {
        const Palette &p = ui.theme.pal;
        const float y = ui.theme.m.header + 22, h = 68, x0 = body.x0 + 56, x1 = body.x1 - 56;
        ui.BeginGroup("ex.path");
        ButtonSpec up = Small("ex.up", text.up, ButtonKind::Secondary, h, 24, 25);
        up.icon = "arrowUp";
        up.enabled = CanUp();
        const Reply u = ui.Button(up, x0, y);
        if (u.activated) Up();
        ButtonSpec go = Small("ex.go", text.go, ButtonKind::Secondary, h, 24, 25);
        const float gw = ui.ButtonWidth(go);
        const Reply g = ui.Button(go, x1 - gw, y);
        const Rect box{x0 + u.w + 14, y, x1 - gw - 14, y + h};
        const KeyboardResult typed = ui.PollKeyboard("ex.path", &box);
        ui.RectFill(box.x0, box.y0, box.x1, box.y1, p.surface, ui.theme.m.radius_control);
        ui.HoverFill("ex.path.box", box.x0, box.y0, box.x1, box.y1, ui.theme.m.radius_control);
        ui.RectLine(box.x0, box.y0, box.x1, box.y1, typed.state == KeyboardResult::Open ? p.accent : p.outline, ui.theme.m.radius_control, ui.theme.m.outline);
        if (ui.Focused("ex.path.box")) ui.FocusRing(box.x0, box.y0, box.x1, box.y1, ui.theme.m.radius_control, 0, ui.theme.m.ring);
        const std::string shown = st.path.empty() ? text.computer : st.path;
        ui.TextFit(Weight::Regular, 25, box.x0 + 22, y + (h - 25 * kLine) / 2, st.path.empty() ? p.text_muted : p.text, shown, box.W() - 44);
        if (ui.Stop("ex.path.box", box).activated) {
            KeyboardSpec k;
            k.owner = "ex.path", k.title = text.path_title, k.text = st.path, k.max_length = 1000;
            k.anchor = box, k.anchor_em = 25, k.anchor_inset = 22;
            ui.OpenKeyboard(k);
        }
        if (typed.state == KeyboardResult::Accepted) Go(typed.text);
        else if (g.activated) Go(st.path);
        ui.EndGroup();
        return Crumbs(x0, y + h + 12, x1);
    }

    // The steps of the path from a place the player knows (home, a card, the root; in browse mode the folder shown),
    // the last four of them; a tap on one goes there.
    float Crumbs(float x0, float y, float x1) {
        const Palette &p = ui.theme.pal;
        struct Step {
            std::string label, path;
        };
        std::vector<Step> steps;
        if (st.path.empty()) {
            steps.push_back({text.computer, ""});
        } else {
            std::string anchor;
            std::string label;
            if (Browse()) {
                anchor = Trim(st.req.root), label = PathName(anchor);
            } else {
                for (const FsPlace &pl : st.places) {
                    const bool kind = pl.kind == PlaceKind::Home || pl.kind == PlaceKind::Removable || pl.kind == PlaceKind::Mount || pl.kind == PlaceKind::Root;
                    if (kind && PathUnder(st.path, pl.path) && pl.path.size() > anchor.size()) anchor = Trim(pl.path), label = PlaceLabel(pl, text);
                }
                if (anchor.empty()) { // the drive, or the root of the path
                    std::string at = st.path;
                    while (!PathParent(at).empty()) at = PathParent(at);
                    anchor = at, label = PathName(at);
                }
            }
            steps.push_back({label, anchor});
            std::string rest = st.path.size() > anchor.size() ? st.path.substr(anchor.size()) : "";
            std::string at = anchor;
            size_t i = 0;
            while (i < rest.size()) {
                while (i < rest.size() && IsSep(rest[i])) i++;
                size_t j = i;
                while (j < rest.size() && !IsSep(rest[j])) j++;
                if (j > i) {
                    at = PathJoin(at, rest.substr(i, j - i));
                    steps.push_back({rest.substr(i, j - i), at});
                }
                i = j;
            }
        }
        const size_t from = steps.size() > 4 ? steps.size() - 4 : 0;
        const float h = 46, em = 23;
        float x = x0;
        ui.BeginGroup("ex.crumbs");
        for (size_t i = from > 0 ? from - 1 : 0; i < steps.size(); ++i) {
            const bool last = i + 1 == steps.size(), more = from > 0 && i == from - 1;
            const std::string label = more ? "\xE2\x80\xA6" : steps[i].label;
            const float w = std::min(250.0f, ui.TextWidth(last ? Weight::SemiBold : Weight::Regular, em, label)) + 24;
            if (x + w > x1) break;
            const std::string id = "ex.crumb:" + std::to_string(i);
            const Rect r{x, y, x + w, y + h};
            ui.HoverFill(id, r.x0, r.y0, r.x1, r.y1, 10);
            if (ui.Focused(id)) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 10, 0, 4);
            ui.TextFit(last ? Weight::SemiBold : Weight::Regular, em, x + 12, y + (h - em * kLine) / 2, last ? p.text : p.text_muted, label, 250);
            if (ui.Stop(id, r).activated && !last) Show(steps[i].path, Why::Enter, steps[i + 1].path);
            x += w;
            if (!last) {
                ui.Icon("chevronRight", x + 2, y + (h - 20) / 2 + 1, 20, p.text_faint, 2.2f);
                x += 24;
            }
        }
        ui.EndGroup();
        return y + h;
    }

    // The place the open folder is in: the longest that holds it; "This computer" for "".
    int CurrentPlace(const std::vector<FsPlace> &shown) const {
        int best = -1;
        size_t len = 0;
        for (size_t i = 0; i < shown.size(); ++i) {
            const FsPlace &pl = shown[i];
            if (pl.kind == PlaceKind::Computer) {
                if (st.path.empty()) return static_cast<int>(i);
                continue;
            }
            if (pl.kind == PlaceKind::AddShare || pl.path.empty()) continue;
            if (!st.path.empty() && PathUnder(st.path, pl.path) && (best < 0 || pl.path.size() > len)) best = static_cast<int>(i), len = pl.path.size();
        }
        return best;
    }

    void Places(float x0, float top, float x1, float bottom) {
        const Palette &p = ui.theme.pal;
        ui.Text(Weight::SemiBold, 21, x0 + 18, top + 6, p.text_muted, text.places);
        std::vector<FsPlace> shown = st.places;
        if (src.Networked()) {
            FsPlace add;
            add.kind = PlaceKind::AddShare;
            shown.push_back(add);
        }
        FsPlace computer;
        computer.kind = PlaceKind::Computer;
        shown.push_back(computer);
        const int current = CurrentPlace(shown);
        ScrollSpec scroll;
        scroll.bar = false, scroll.edge = 80, scroll.rail = true;
        const float vy0 = top + 44, off = ui.BeginScroll("ex.places", Rect{x0, vy0, x1, bottom}, scroll);
        float y = vy0 + 2 - off;
        ui.BeginGroup("ex.places");
        for (size_t i = 0; i < shown.size(); ++i) {
            const FsPlace &pl = shown[i];
            const std::string id = "ex.place:" + std::to_string(i);
            const bool here = static_cast<int>(i) == current;
            const Rect r{x0, y, x1, y + kPlaceRow};
            ui.HoverFill(id, r.x0, r.y0, r.x1, r.y1, 12);
            if (ui.Focused(id)) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 12, p.focus_fill, ui.theme.m.ring);
            if (here) ui.RectFill(x0 + 4, y + (kPlaceRow - 38) / 2, x0 + 9, y + (kPlaceRow + 38) / 2, p.accent, 1.5f);
            const uint32_t ink = here ? p.accent : p.text_muted;
            ui.Icon(PlaceIcon(pl.kind), x0 + 22, y + (kPlaceRow - 32) / 2, 32, ink, 1.9f);
            const std::string label = PlaceLabel(pl, text), detail = PlaceDetail(pl, text);
            // a share's own button at the right: its form (right reaches it; Select too while the share has the focus)
            const bool editable = src.Networked() && !pl.address.empty();
            const float tx = x0 + 22 + 32 + 16, tw = x1 - tx - 8 - (editable ? 56 : 0);
            if (editable) {
                const std::string eid = "ex.pedit:" + std::to_string(i);
                const Rect er{x1 - 56, y + (kPlaceRow - 52) / 2, x1 - 4, y + (kPlaceRow + 52) / 2};
                ui.HoverFill(eid, er.x0, er.y0, er.x1, er.y1, 26);
                if (ui.Focused(eid)) ui.FocusRing(er.x0, er.y0, er.x1, er.y1, 26, p.focus_fill, ui.theme.m.ring);
                ui.Icon("settings", er.x0 + 12, er.y0 + 12, 28, p.text_muted, 1.9f);
                if (ui.Stop(eid, er).activated || (ui.Focused(id) && ui.Pressed(Pad::Select))) OpenForm(pl.address, "");
                if (ui.Focused(id) || ui.Focused(eid)) editable_focused = true;
            }
            if (detail.empty()) {
                ui.TextRoll(id, here ? Weight::SemiBold : Weight::Regular, 24, tx, y + (kPlaceRow - 24 * kLine) / 2, here ? p.accent : p.text, label, tw);
            } else {
                ui.TextRoll(id, here ? Weight::SemiBold : Weight::Regular, 24, tx, y + 4, here ? p.accent : p.text, label, tw);
                ui.TextFit(Weight::Regular, 19, tx, y + 4 + 24 * kLine - 4, p.text_muted, detail, tw);
            }
            if (ui.Stop(id, Rect{r.x0, r.y0, editable ? x1 - 60 : r.x1, r.y1}).activated) {
                if (pl.kind == PlaceKind::AddShare) OpenForm("", "");
                else if (pl.kind == PlaceKind::Network && src.Networked() && IsNetworkAddress(pl.path) && !src.IsRemote(pl.path)) ConnectKnown(pl.path);
                else Show(pl.path, Why::Enter);
            }
            if (st.focus_zone == "places" && here) ui.SetFocus(id);
            y += kPlaceRow + 4;
        }
        ui.EndGroup();
        if (st.focus_zone == "places" && current < 0) ui.SetFocus("ex.place:0");
        ui.EndScroll(y + off - vy0 + 12);
    }

    void List(float x0, float top, float x1, float bottom) {
        const Palette &p = ui.theme.pal;
        const float rx0 = x0 + 12, rx1 = x1 - 12;
        const float size_r = rx1 - 20, mod_r = size_r - kSizeCol;
        const bool drives = st.path.empty();
        ui.Text(Weight::SemiBold, 21, rx0 + 18 + 34 + 18, top + 6, p.text_muted, text.name);
        if (!drives) {
            ui.Text(Weight::SemiBold, 21, mod_r - ui.TextWidth(Weight::SemiBold, 21, text.modified), top + 6, p.text_muted, text.modified);
            ui.Text(Weight::SemiBold, 21, size_r - ui.TextWidth(Weight::SemiBold, 21, text.size), top + 6, p.text_muted, text.size);
        }
        ScrollSpec scroll;
        scroll.edge = 2 * (kRow + kRowGap);
        const float vy0 = top + 44, off = ui.BeginScroll("ex.list:" + st.path, Rect{x0, vy0, x1, bottom}, scroll);
        const float y0 = vy0 + 2 - off;
        // which line has the focus: always a stop, whatever is shown, so the scroll viewer follows it
        int focused = -1;
        const std::string &f = ui.Focus();
        if (f.rfind("ex.e:", 0) == 0) focused = atoi(f.c_str() + 5);
        int want = -1;
        const bool pending = st.focus_pending; // a folder opened below sets it anew, for the next frame
        if (pending) {
            want = 0;
            for (size_t i = 0; i < st.lines.size(); ++i)
                if (!st.focus_path.empty() && Lower(st.lines[i].path) == Lower(st.focus_path)) want = static_cast<int>(i);
        }
        ui.BeginGroup("ex.list");
        const float step = kRow + kRowGap;
        for (size_t i = 0; i < st.lines.size(); ++i) {
            const float y = y0 + static_cast<float>(i) * step;
            const bool near = y + step > vy0 - 3 * step && y < bottom + 3 * step;
            const int index = static_cast<int>(i);
            if (!near && index != focused && index != want) continue;
            const FsEntry &e = st.lines[i];
            const std::string id = "ex.e:" + std::to_string(i);
            const Rect r{rx0, y, rx1, y + kRow};
            if (near) {
                ui.HoverFill(id, r.x0, r.y0, r.x1, r.y1, 12);
                if (ui.Focused(id)) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 12, p.focus_fill, ui.theme.m.ring);
                const float a = e.dimmed ? 0.42f : 1.0f;
                const bool accent = e.folder || e.match;
                ui.Icon(FileIcon(e, drives), rx0 + 18, y + (kRow - 34) / 2, 34, accent ? p.accent : p.text_muted, 1.9f, a);
                const float nx = rx0 + 18 + 34 + 18;
                const float name_r = drives ? size_r - 200 : e.detail.empty() ? mod_r - kModCol + 12 : size_r - 200;
                ui.TextRoll(id, Weight::Regular, 26, nx, y + (kRow - 26 * kLine) / 2, p.text, e.name, std::max(40.0f, name_r - nx), a);
                const float ty = y + (kRow - 21 * kLine) / 2;
                if (!e.detail.empty()) {
                    ui.Text(Weight::Regular, 21, size_r - ui.TextWidth(Weight::Regular, 21, e.detail), ty, p.text_muted, e.detail, a);
                } else {
                    const std::string date = FsDateText(e.mtime), size = e.folder ? "" : FsSizeText(e.size);
                    if (!date.empty()) ui.Text(Weight::Regular, 21, mod_r - ui.TextWidth(Weight::Regular, 21, date), ty, p.text_muted, date, a);
                    if (!size.empty()) ui.Text(Weight::Regular, 21, size_r - ui.TextWidth(Weight::Regular, 21, size), ty, p.text_muted, size, a);
                }
            }
            if (ui.Stop(id, r, i == 0 ? kStopDefault : 0u).activated) {
                const FsEntry copy = e; // Activate may list another folder in the lines' place: the rest waits a frame
                Activate(copy);
                break;
            }
        }
        ui.EndGroup();
        const float content = static_cast<float>(st.lines.size()) * step;
        if (st.lines.empty()) { // an empty folder, nothing that is taken here, a folder that cannot be opened
            std::string why = Browse() ? text.empty_folder : text.empty;
            const char *icon = "folder";
            if (st.listing.problem == FsListing::Denied) why = text.denied, icon = "lock";
            else if (st.listing.problem == FsListing::Missing) why = text.missing, icon = "warning";
            else if (st.listing.problem == FsListing::Unreadable) why = text.unreadable, icon = "warning";
            else if (st.hidden > 0) why = Fill(text.empty_hidden, std::to_string(st.hidden));
            const float cy = (vy0 + bottom) / 2 - 40, cx = (x0 + x1) / 2;
            ui.Icon(icon, cx - 42, cy - 70, 84, p.text_faint, 1.4f);
            const float w = std::min(x1 - x0 - 120, ui.TextWidth(Weight::Regular, ui.theme.type.caption, why));
            ui.TextWrap(Weight::Regular, ui.theme.type.caption, cx - w / 2, cy + 30, p.text_muted, why, w + 2, ui.theme.type.caption_line);
        }
        if (want >= 0 && !st.lines.empty()) {
            ui.SetFocus("ex.e:" + std::to_string(std::min<size_t>(static_cast<size_t>(want), st.lines.size() - 1)));
            st.focus_pending = false;
        } else if (pending) {
            st.focus_pending = false;
        }
        if (st.focus_zone == "list" && !st.lines.empty()) {
            ui.SetFocus("ex.e:" + std::to_string(focused >= 0 && focused < static_cast<int>(st.lines.size()) ? focused : 0));
        }
        ui.EndScroll(content + 14);
    }

    void Footer(const Rect &body, float top) {
        const Palette &p = ui.theme.pal;
        const float x0 = body.x0 + 56, x1 = body.x1 - 56, h = 76, by = top + (kFooter - h) / 2;
        ui.RectFill(x0, top, x1, top + ui.theme.m.rule, p.rule);
        ui.BeginGroup("ex.footer");
        float right = x1;
        if (st.req.mode == ExplorerMode::PickFolder) {
            ButtonSpec use = Small("ex.use", text.use_folder, ButtonKind::Primary, h, 34, 27);
            use.icon = "check";
            use.enabled = !st.path.empty() && st.listing.problem != FsListing::Missing;
            const float w = ui.ButtonWidth(use);
            if (ui.Button(use, right - w, by).activated) Pick(st.path, true);
            if (st.focus_zone == "use" && use.enabled) ui.SetFocus("ex.use");
            right -= w + 16;
        }
        if (src.CanOpenExternally() && !st.path.empty() && !src.IsRemote(st.path)) {
            ButtonSpec ext = Small("ex.system", text.open_system, ButtonKind::Secondary, h, 30, 25);
            ext.icon = "folder";
            const float w = ui.ButtonWidth(ext);
            if (ui.Button(ext, right - w, by).activated) src.OpenExternally(st.path);
            right -= w + 16;
        }
        ui.EndGroup();
        const uint32_t ink = st.note_tone == 2 ? p.bad : st.note_tone == 1 ? p.good : p.text_muted;
        const float tw = right - 8 - (x0 + 4);
        if (st.copying) { // what is copied, how far, a bar under it
            const uint64_t done = st.copying->done, total = st.copying->total;
            const float f = total > 0 ? static_cast<float>(static_cast<double>(done) / static_cast<double>(total)) : 0.0f;
            std::string line = Fill(text.share_copying, PathName(st.copying->path));
            if (total > 0) line += "  " + std::to_string(static_cast<int>(f * 100)) + "%  (" + FsSizeText(static_cast<long long>(done)) + " / " + FsSizeText(static_cast<long long>(total)) + ")";
            ui.TextFit(Weight::Regular, 22, x0 + 4, top + kFooter / 2 - 30, p.text_muted, line, tw);
            ui.RectFill(x0 + 4, top + kFooter / 2 + 8, x0 + 4 + tw, top + kFooter / 2 + 18, p.track, 5);
            ui.RectFill(x0 + 4, top + kFooter / 2 + 8, x0 + 4 + std::max(10.0f, tw * f), top + kFooter / 2 + 18, p.accent, 5);
            return;
        }
        std::vector<std::string> lines = ui.Lines(Weight::Regular, 22, st.note, tw);
        if (lines.size() > 3) lines.resize(3);
        float y = top + (kFooter - static_cast<float>(lines.size()) * 30) / 2;
        for (const std::string &l : lines) {
            ui.Text(Weight::Regular, 22, x0 + 4, y + (30 - 22 * kLine) / 2, ink, l);
            y += 30;
        }
    }

    void Draw(float bottom) {
        const Palette &p = ui.theme.pal;
        const float w = std::min(kWidth, ui.W() - 120);
        const Rect body{ui.W() - w, 0, ui.W(), bottom};
        ui.RectFill(0, 0, ui.W(), bottom, p.dim);
        ui.BeginLayer(kLayer, body, true);
        ui.RectFill(body.x0, body.y0, body.x1, body.y1, p.background, 0); // overlays are square
        Header(body);
        if (!st.open) return ui.EndLayer();
        const float top = PathRow(body) + 8, foot = bottom - kFooter;
        float lx0 = body.x0 + 32;
        if (ShowPlaces()) {
            Places(body.x0 + 44, top, body.x0 + kPlaces - 18, foot);
            ui.RectFill(body.x0 + kPlaces - 1.5f, top + 10, body.x0 + kPlaces, foot - 10, p.rule);
            lx0 = body.x0 + kPlaces + 6;
        }
        if (st.open) List(lx0, top, body.x1 - 32, foot);
        if (st.open) Footer(body, foot);
        st.focus_zone.clear();
        ui.EndLayer();
    }
};

} // namespace

void ExplorerOpen(ExplorerState &st, const ExplorerRequest &req) {
    std::vector<std::pair<std::string, std::string>> last = std::move(st.last);
    st = ExplorerState();
    st.last = std::move(last);
    st.req = req;
    st.open = true;
}

ExplorerOut explorer_view(Ui &ui, ExplorerState &st, FileSource &src, const ExplorerText &text, float bottom) {
    Explorer ex{ui, st, src, text, {}};
    if (!st.open) {
        ex.out.closed = true;
        return ex.out;
    }
    if (!st.listed) { // the first listing: the start, the purpose's last folder, else Downloads, else home
        std::string start = st.req.mode == ExplorerMode::Browse ? st.req.root : st.req.start;
        if (!start.empty() && src.Kind(start) == 0) {
            const std::string file = start;
            start = PathParent(file);
            st.focus_path = file;
        }
        if (start.empty())
            for (const auto &l : st.last)
                if (l.first == st.req.purpose) start = l.second;
        if (start.empty()) {
            st.places = src.Places();
            for (const PlaceKind k : {PlaceKind::Downloads, PlaceKind::Home})
                for (const FsPlace &p : st.places)
                    if (start.empty() && p.kind == k) start = p.path;
        }
        const std::string focus = st.focus_path;
        ex.Show(start, Why::Open, focus);
    }
    ex.PollShares();
    ex.PollCopy();
    if (!st.open) return ex.out; // a copy came: picked
    // the share's form over the explorer takes the buttons while it is up
    if (st.share_form.open) {
        ex.Draw(bottom);
        const ShareFormOut f = share_form_view(ui, st.share_form, text, src.SharePortSettable(), src.SharePasswordsLast(), bottom, ex.out.hints);
        if (f.connect) ex.ConnectForm();
        if (f.forget) ex.ForgetShare();
        if (f.close && !st.share_form.busy) st.share_form.open = false;
        ex.out.back_used = ui.Pressed(Pad::Back);
        return ex.out;
    }
    // the buttons the explorer takes for itself while it is up
    if (st.copying && (ui.LayerDismissed(kLayer) || ui.Pressed(Pad::Back))) st.copying->cancel = true, ex.out.back_used = ui.Pressed(Pad::Back);
    else if (ui.LayerDismissed(kLayer)) ex.Close();
    else if (ui.Pressed(Pad::Back)) ex.Back();
    else if (ui.Pressed(Pad::X) && st.req.mode == ExplorerMode::PickFolder && !st.path.empty()) ex.Pick(st.path, true);
    else if (ui.Pressed(Pad::Y)) {
        st.show_all = !st.show_all;
        std::string focus;
        const std::string &f = ui.Focus();
        if (f.rfind("ex.e:", 0) == 0) {
            const size_t i = static_cast<size_t>(atoi(f.c_str() + 5));
            if (i < st.lines.size()) focus = st.lines[i].path;
        }
        ex.Lines();
        st.focus_path = focus, st.focus_pending = true;
    } else if (ui.Pressed(Pad::LB) && ex.ShowPlaces()) st.focus_zone = "places";
    else if (ui.Pressed(Pad::RB)) st.focus_zone = "list";
    else if (ui.Pressed(Pad::Start) && src.CanOpenExternally() && !st.path.empty() && !src.IsRemote(st.path)) src.OpenExternally(st.path);

    if (st.open) ex.Draw(bottom);
    if (st.open && st.copying) {
        ex.out.hints.push_back({Pad::Back, text.share_cancel});
    } else if (st.open) {
        std::vector<Hint> &h = ex.out.hints;
        if (ex.ShowPlaces()) h.push_back({Pad::LB, text.hint_places});
        h.push_back({Pad::RB, text.hint_list});
        h.push_back({Pad::Y, st.show_all ? text.hint_fewer : text.hint_all});
        if (st.req.mode == ExplorerMode::PickFolder) h.push_back({Pad::X, text.hint_use});
        if (ex.editable_focused) h.push_back({Pad::Select, text.share_edit});
        if (src.CanOpenExternally() && !st.path.empty() && !src.IsRemote(st.path)) h.push_back({Pad::Start, text.hint_system});
    }
    return ex.out;
}

} // namespace infinity::ui
