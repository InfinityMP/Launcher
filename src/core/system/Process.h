#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace infinity::core::system {

// A program to start: everything resolved (no placeholders left).
struct ProcessSpec {
    std::string program;                        // absolute path
    std::vector<std::string> args;
    std::map<std::string, std::string> env;     // added to (or replacing in) the launcher's own environment
    std::vector<std::string> unset_env;         // removed from it
    std::string cwd;
    bool capture_output = false;                // stdout and stderr come to the line callback
    bool new_console = false;                   // Windows: never a console window for the child
    bool outlives_launcher = false;             // goes on when the launcher closes, even while its output is read
    std::string input;                          // written to the child's input, which then ends ("": the launcher's own)
};

// A started program.
class IProcess {
  public:
    virtual ~IProcess() = default;
    virtual int64_t Pid() const = 0;
    // The exit code once it ended; nullopt while it runs.
    virtual std::optional<int> ExitCode() = 0;
    // Waits until it ends or timeout_ms passes (-1 forever). The exit code, or nullopt on timeout.
    virtual std::optional<int> Wait(int timeout_ms) = 0;
    // Asks it to stop (closes its windows and those of the programs it started / SIGTERM); kills it when force.
    virtual void Stop(bool force) = 0;
    // Once it ended: the same program that it started and that goes on in its place (a game that restarts itself); null: none.
    virtual std::unique_ptr<IProcess> Restarted() { return nullptr; } // Linux: it replaces itself, and is the same process
};

// Starts programs. on_line gets each line the child prints (stdout and stderr, without the line break), on a
// thread of its own, when spec.capture_output.
class IProcessLauncher {
  public:
    virtual ~IProcessLauncher() = default;
    using LineHandler = std::function<void(const std::string &line)>;
    // null with error set when it could not start.
    virtual std::unique_ptr<IProcess> Start(const ProcessSpec &spec, LineHandler on_line, std::string *error) = 0;
};

} // namespace infinity::core::system
