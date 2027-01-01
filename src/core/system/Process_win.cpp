#include "core/system/NativeProcessLauncher.h"

#include <algorithm>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// after windows.h
#include <tlhelp32.h>

namespace infinity::core::system {

namespace {

std::wstring Wide(const std::string &s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string Narrow(const wchar_t *s, size_t n) {
    if (!n) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, s, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, static_cast<int>(n), out.data(), len, nullptr, nullptr);
    return out;
}

// One argument quoted the way CommandLineToArgvW and the C runtime read it back.
void AppendQuoted(std::wstring &cmd, const std::wstring &arg) {
    if (!cmd.empty()) cmd += L' ';
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        cmd += arg;
        return;
    }
    cmd += L'"';
    for (auto it = arg.begin();; ++it) {
        size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') ++it, ++backslashes;
        if (it == arg.end()) {
            cmd.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') cmd.append(backslashes * 2 + 1, L'\\');
        else cmd.append(backslashes, L'\\');
        cmd += *it;
    }
    cmd += L'"';
}

// The launcher's environment with spec's changes: a sorted, double-NUL-ended block.
std::wstring Environment(const ProcessSpec &spec) {
    std::vector<std::pair<std::wstring, std::wstring>> vars;
    if (wchar_t *block = GetEnvironmentStringsW()) {
        for (const wchar_t *p = block; *p; p += wcslen(p) + 1) {
            const std::wstring entry(p);
            const auto eq = entry.find(L'=', 1); // "=C:=C:\..." entries start with '='
            if (eq == std::wstring::npos) continue;
            vars.emplace_back(entry.substr(0, eq), entry.substr(eq + 1));
        }
        FreeEnvironmentStringsW(block);
    }
    auto same = [](const std::wstring &a, const std::wstring &b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; };
    for (const std::string &name : spec.unset_env)
        std::erase_if(vars, [&](const auto &v) { return same(v.first, Wide(name)); });
    for (const auto &[name, value] : spec.env) {
        const std::wstring n = Wide(name);
        std::erase_if(vars, [&](const auto &v) { return same(v.first, n); });
        vars.emplace_back(n, Wide(value));
    }
    std::sort(vars.begin(), vars.end(), [](const auto &a, const auto &b) { return _wcsicmp(a.first.c_str(), b.first.c_str()) < 0; });
    std::wstring out;
    for (const auto &[n, v] : vars) out += n + L"=" + v + L'\0';
    out += L'\0';
    return out;
}

class WinProcess final : public IProcess {
  public:
    WinProcess(HANDLE process, HANDLE job, DWORD pid, HANDLE out_read, IProcessLauncher::LineHandler on_line)
        : process_(process), job_(job), pid_(pid), image_(Image(process)) {
        if (out_read) reader_ = std::thread([out_read, on_line = std::move(on_line)] { ReadLines(out_read, on_line); });
    }
    ~WinProcess() override {
        // a game still running when the launcher quits goes on: its reader ends with its output
        if (reader_.joinable()) {
            if (Wait(0)) reader_.join();
            else reader_.detach();
        }
        CloseHandle(process_);
        if (job_) CloseHandle(job_);
    }

    int64_t Pid() const override { return pid_; }

    std::optional<int> ExitCode() override { return Wait(0); }

    std::optional<int> Wait(int timeout_ms) override {
        if (WaitForSingleObject(process_, timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms)) != WAIT_OBJECT_0) return std::nullopt;
        DWORD code = 0;
        GetExitCodeProcess(process_, &code);
        return static_cast<int>(code);
    }

    void Stop(bool force) override {
        if (!force) {
            // a window to close: the game saves and quits as when the player closes it. The game may be a program
            // this one started (a recomp's own launcher starting its game), so its descendants' windows close too.
            std::vector<DWORD> family = Descendants(pid_);
            EnumWindows(
                [](HWND w, LPARAM p) -> BOOL {
                    DWORD owner = 0;
                    GetWindowThreadProcessId(w, &owner);
                    const auto &pids = *reinterpret_cast<const std::vector<DWORD> *>(p);
                    if (std::find(pids.begin(), pids.end(), owner) != pids.end() && IsWindowVisible(w)) PostMessageW(w, WM_CLOSE, 0, 0);
                    return TRUE;
                },
                reinterpret_cast<LPARAM>(&family));
            return;
        }
        if (job_) TerminateJobObject(job_, 1);
        else TerminateProcess(process_, 1);
    }

    std::unique_ptr<IProcess> Restarted() override {
        if (image_.empty()) return nullptr;
        for (const DWORD pid : Children(pid_)) { // (process_ is held: no other process has its number)
            const HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, pid);
            if (!process) continue;
            if (WaitForSingleObject(process, 0) == WAIT_TIMEOUT && _wcsicmp(Image(process).c_str(), image_.c_str()) == 0) {
                HANDLE job = nullptr;
                if (job_) DuplicateHandle(GetCurrentProcess(), job_, GetCurrentProcess(), &job, 0, FALSE, DUPLICATE_SAME_ACCESS);
                return std::make_unique<WinProcess>(process, job, pid, nullptr, nullptr);
            }
            CloseHandle(process);
        }
        return nullptr;
    }

  private:
    // The file a process runs.
    static std::wstring Image(HANDLE process) {
        std::wstring path(32768, L'\0');
        DWORD length = static_cast<DWORD>(path.size());
        path.resize(QueryFullProcessImageNameW(process, 0, path.data(), &length) ? length : 0);
        return path;
    }

    static std::vector<DWORD> Children(DWORD pid) {
        std::vector<DWORD> children;
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return children;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof entry;
        for (BOOL found = Process32FirstW(snapshot, &entry); found; found = Process32NextW(snapshot, &entry))
            if (entry.th32ParentProcessID == pid && entry.th32ProcessID != pid) children.push_back(entry.th32ProcessID);
        CloseHandle(snapshot);
        return children;
    }

    // pid and every process started under it, as the system lists them now.
    static std::vector<DWORD> Descendants(DWORD pid) {
        std::vector<DWORD> family{pid};
        std::vector<std::pair<DWORD, DWORD>> all; // (process, parent)
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return family;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof entry;
        for (BOOL found = Process32FirstW(snapshot, &entry); found; found = Process32NextW(snapshot, &entry))
            all.emplace_back(entry.th32ProcessID, entry.th32ParentProcessID);
        CloseHandle(snapshot);
        for (size_t i = 0; i < family.size(); ++i)
            for (const auto &[process, parent] : all)
                if (parent == family[i] && process != pid && std::find(family.begin(), family.end(), process) == family.end())
                    family.push_back(process);
        return family;
    }

    static void ReadLines(HANDLE pipe, const IProcessLauncher::LineHandler &on_line) {
        std::string pending;
        char buffer[4096];
        DWORD n = 0;
        while (ReadFile(pipe, buffer, sizeof buffer, &n, nullptr) && n) {
            pending.append(buffer, n);
            size_t start = 0, eol;
            while ((eol = pending.find('\n', start)) != std::string::npos) {
                std::string line = pending.substr(start, eol - start);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (on_line) on_line(line);
                start = eol + 1;
            }
            pending.erase(0, start);
        }
        if (!pending.empty() && on_line) on_line(pending);
        CloseHandle(pipe);
    }

    HANDLE process_;
    HANDLE job_;
    DWORD pid_;
    std::wstring image_;
    std::thread reader_;
};

} // namespace

std::unique_ptr<IProcess> NativeProcessLauncher::Start(const ProcessSpec &spec, LineHandler on_line, std::string *error) {
    std::wstring cmd;
    AppendQuoted(cmd, Wide(spec.program));
    for (const std::string &a : spec.args) AppendQuoted(cmd, Wide(a));
    std::wstring env = Environment(spec);
    const std::wstring cwd = Wide(spec.cwd);

    HANDLE out_read = nullptr, out_write = nullptr;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    if (spec.capture_output) {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        if (!CreatePipe(&out_read, &out_write, &sa, 0)) {
            if (error) *error = "CreatePipe failed";
            return nullptr;
        }
        SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = out_write;
        si.hStdError = out_write;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }
    HANDLE in_read = nullptr, in_write = nullptr;
    if (!spec.input.empty()) {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        if (!CreatePipe(&in_read, &in_write, &sa, 0)) {
            if (out_read) CloseHandle(out_read), CloseHandle(out_write);
            if (error) *error = "CreatePipe failed";
            return nullptr;
        }
        SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
        if (!spec.capture_output) {
            si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
            si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        }
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in_read;
    }
    const BOOL inherit = spec.capture_output || in_read;

    // the job ends what the process started with it when Stop(force) is asked, or when the launcher dies
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job && spec.capture_output && !spec.outlives_launcher) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    }

    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | (spec.new_console ? CREATE_NO_WINDOW : 0);
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, inherit, flags, env.data(),
                                   cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    if (out_write) CloseHandle(out_write);
    if (in_read) CloseHandle(in_read);
    if (!ok) {
        const DWORD code = GetLastError();
        if (in_write) CloseHandle(in_write);
        if (out_read) CloseHandle(out_read);
        if (job) CloseHandle(job);
        if (error) {
            wchar_t text[256] = {};
            FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, 256, nullptr);
            *error = spec.program + ": " + Narrow(text, wcslen(text));
        }
        return nullptr;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) CloseHandle(job), job = nullptr;
    // A program with a window of its own (a game) takes the keyboard when it opens, and so may the one it starts: Windows
    // gives it only to a program the one in front allows. Without this a game can open behind its launcher's focus, where
    // a controller plays it but its keys (F1, the menu) go elsewhere.
    if (!spec.new_console) AllowSetForegroundWindow(ASFW_ANY);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    if (in_write) {
        // what it reads, then the end of it
        DWORD wrote = 0;
        for (size_t at = 0; at < spec.input.size(); at += wrote)
            if (!WriteFile(in_write, spec.input.data() + at, static_cast<DWORD>(spec.input.size() - at), &wrote, nullptr) || !wrote) break;
        CloseHandle(in_write);
    }
    return std::make_unique<WinProcess>(pi.hProcess, job, pi.dwProcessId, out_read, std::move(on_line));
}

} // namespace infinity::core::system
