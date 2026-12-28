#include "core/platform/DesktopOpen.h"

#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <vector>

#include "core/log/Log.h"
#include "core/platform/ChildEnvironment.h"
#include "core/platform/Paths.h"

namespace infinity::core::platform {

namespace {

// Runs argv[0] (a full path) twice forked: the grandchild belongs to init, so nobody has to wait for it; the child is
// waited for here at once. Everything is built before fork: after it, only async-signal-safe calls.
bool SpawnDetached(std::vector<std::string> args, std::vector<std::string> env, const std::string &folder = {}) {
    std::vector<char *> argv, envp;
    for (std::string &a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    for (std::string &e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    const pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        setsid();
        const pid_t grandchild = fork();
        if (grandchild == 0) {
            if (!folder.empty() && chdir(folder.c_str()) != 0) _exit(126);
            execve(argv[0], argv.data(), envp.data());
            _exit(127);
        }
        _exit(grandchild < 0 ? 1 : 0);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0)
        if (errno != EINTR) return true; // reaped elsewhere (SIGCHLD ignored): it was started
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

} // namespace

bool RunProgram(const std::filesystem::path &program) {
    if (access(program.c_str(), X_OK) != 0) return false;
    return SpawnDetached({ToUtf8(program)}, ChildEnvironment(CurrentEnvironment(), CurrentPackageFolders(), ChildKind::Program), program.parent_path().string());
}

bool OpenWithDesktop(const std::string &address) {
#if defined(__APPLE__)
    const std::vector<std::vector<std::string>> commands = {{"open", address}};
#else
    const std::vector<std::vector<std::string>> commands = {{"xdg-open", address}, {"gio", "open", address}};
#endif
    for (std::vector<std::string> command : commands) {
        const std::filesystem::path program = FindOnPath(command.front());
        if (program.empty() || access(program.c_str(), X_OK) != 0) continue;
        command.front() = ToUtf8(program);
        if (SpawnDetached(command, ChildEnvironment(CurrentEnvironment(), CurrentPackageFolders(), ChildKind::Desktop))) return true;
    }
    log::Warning("desktop: nothing opens {} (neither xdg-open nor gio is there)", address);
    return false;
}

} // namespace infinity::core::platform
