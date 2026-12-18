#include "core/system/NativeProcessLauncher.h"

#include "core/platform/ChildEnvironment.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace infinity::core::system {

namespace {

class PosixProcess final : public IProcess {
  public:
    PosixProcess(pid_t pid, int out_read, IProcessLauncher::LineHandler on_line) : pid_(pid) {
        if (out_read >= 0) reader_ = std::thread([out_read, on_line = std::move(on_line)] { ReadLines(out_read, on_line); });
    }
    ~PosixProcess() override {
        // a game still running when the launcher quits goes on: its reader ends with its output
        if (!reader_.joinable()) return;
        if (Wait(0)) reader_.join();
        else reader_.detach();
    }

    int64_t Pid() const override { return pid_; }
    std::optional<int> ExitCode() override { return Wait(0); }

    std::optional<int> Wait(int timeout_ms) override {
        if (exit_) return exit_;
        for (int waited = 0;; waited += 20) {
            int status = 0;
            const pid_t r = waitpid(pid_, &status, WNOHANG);
            if (r == pid_) {
                exit_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status); // as a shell reports a signal
                return exit_;
            }
            if (r < 0 && errno != EINTR) return exit_ = -1;
            if (timeout_ms >= 0 && waited >= timeout_ms) return std::nullopt;
            usleep(20000);
        }
    }

    void Stop(bool force) override {
        if (!exit_) kill(-pid_, force ? SIGKILL : SIGTERM); // the whole group: a setup's compilers too
    }

  private:
    static void ReadLines(int fd, const IProcessLauncher::LineHandler &on_line) {
        std::string pending;
        char buffer[4096];
        ssize_t n;
        while ((n = read(fd, buffer, sizeof buffer)) > 0 || (n < 0 && errno == EINTR)) {
            if (n < 0) continue;
            pending.append(buffer, static_cast<size_t>(n));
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
        close(fd);
    }

    pid_t pid_;
    std::optional<int> exit_;
    std::thread reader_;
};

} // namespace

std::unique_ptr<IProcess> NativeProcessLauncher::Start(const ProcessSpec &spec, LineHandler on_line, std::string *error) {
    // everything the child needs is built before fork: after it, only async-signal-safe calls
    std::vector<std::string> args{spec.program};
    args.insert(args.end(), spec.args.begin(), spec.args.end());
    std::vector<char *> argv;
    for (std::string &a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    // the launcher's environment without its AppImage's (a recomp reading APPIMAGE would take the launcher's for its own)
    std::vector<std::string> env;
    for (const std::string &entry :
         platform::ChildEnvironment(platform::CurrentEnvironment(), platform::CurrentPackageFolders(), platform::ChildKind::Program)) {
        const std::string name = entry.substr(0, entry.find('='));
        bool drop = spec.env.count(name) > 0;
        for (const std::string &u : spec.unset_env) drop = drop || u == name;
        if (!drop) env.push_back(entry);
    }
    for (const auto &[name, value] : spec.env) env.push_back(name + "=" + value);
    std::vector<char *> envp;
    for (std::string &e : env) envp.push_back(e.data());
    envp.push_back(nullptr);

    int pipe_fds[2] = {-1, -1};
    if (spec.capture_output && pipe2(pipe_fds, O_CLOEXEC) != 0) {
        if (error) *error = std::string("pipe: ") + std::strerror(errno);
        return nullptr;
    }
    int in_fds[2] = {-1, -1};
    if (!spec.input.empty() && pipe2(in_fds, O_CLOEXEC) != 0) {
        if (error) *error = std::string("pipe: ") + std::strerror(errno);
        return nullptr;
    }
    int status_fds[2]; // the child writes errno here when exec fails; closed on a good exec
    if (pipe2(status_fds, O_CLOEXEC) != 0) {
        if (error) *error = std::string("pipe: ") + std::strerror(errno);
        return nullptr;
    }

    const pid_t pid = fork();
    if (pid < 0) {
        if (error) *error = std::string("fork: ") + std::strerror(errno);
        return nullptr;
    }
    if (pid == 0) {
        setpgid(0, 0);
        if (in_fds[0] >= 0) dup2(in_fds[0], STDIN_FILENO);
        if (pipe_fds[1] >= 0) {
            dup2(pipe_fds[1], STDOUT_FILENO);
            dup2(pipe_fds[1], STDERR_FILENO);
        }
        if (!spec.cwd.empty() && chdir(spec.cwd.c_str()) != 0) {
            const int e = errno;
            (void)!write(status_fds[1], &e, sizeof e);
            _exit(127);
        }
        execve(spec.program.c_str(), argv.data(), envp.data());
        const int e = errno;
        (void)!write(status_fds[1], &e, sizeof e);
        _exit(127);
    }
    setpgid(pid, pid);
    close(status_fds[1]);
    if (in_fds[0] >= 0) close(in_fds[0]);
    if (pipe_fds[1] >= 0) close(pipe_fds[1]);
    int child_errno = 0;
    const ssize_t got = read(status_fds[0], &child_errno, sizeof child_errno);
    close(status_fds[0]);
    if (in_fds[1] >= 0) {
        // what it reads, then the end of it (a child that stops reading early ends the writing: no SIGPIPE)
        signal(SIGPIPE, SIG_IGN);
        for (size_t at = 0; at < spec.input.size();) {
            const ssize_t n = write(in_fds[1], spec.input.data() + at, spec.input.size() - at);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            at += static_cast<size_t>(n);
        }
        close(in_fds[1]);
    }
    if (got == sizeof child_errno) {
        waitpid(pid, nullptr, 0);
        if (pipe_fds[0] >= 0) close(pipe_fds[0]);
        if (error) *error = spec.program + ": " + std::strerror(child_errno);
        return nullptr;
    }
    return std::make_unique<PosixProcess>(pid, pipe_fds[0], std::move(on_line));
}

} // namespace infinity::core::system
