#include "core/system/NativeProcessLauncher.h"

#include <algorithm>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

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
        : process_(process), job_(job), pid_(pid) {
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
            // a window to close: the game saves and quits as when the player closes it
            EnumWindows(
                [](HWND w, LPARAM p) -> BOOL {
                    DWORD owner = 0;
                    GetWindowThreadProcessId(w, &owner);
                    if (owner == static_cast<DWORD>(p) && IsWindowVisible(w)) PostMessageW(w, WM_CLOSE, 0, 0);
                    return TRUE;
                },
                static_cast<LPARAM>(pid_));
            return;
        }
        if (job_) TerminateJobObject(job_, 1);
        else TerminateProcess(process_, 1);
    }

  private:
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

    // the job ends what the process started with it when Stop(force) is asked, or when the launcher dies
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job && spec.capture_output) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    }

    PROCESS_INFORMATION pi{};
    const DWORD flags = CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED | (spec.new_console ? CREATE_NO_WINDOW : 0);
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, spec.capture_output, flags, env.data(),
                                   cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    if (out_write) CloseHandle(out_write);
    if (!ok) {
        const DWORD code = GetLastError();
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
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    return std::make_unique<WinProcess>(pi.hProcess, job, pi.dwProcessId, out_read, std::move(on_line));
}

} // namespace infinity::core::system
