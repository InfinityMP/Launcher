#pragma once

#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace infinity::core::log {

enum class Level { Debug, Info, Warning, Error };

std::string_view LevelName(Level level);

// Where log lines go. Implementations must be safe to call from any thread.
class ILogSink {
  public:
    virtual ~ILogSink() = default;
    virtual void Write(Level level, std::string_view line) = 0;
};

// Appends lines to a file, flushed at once so a crash loses nothing.
class FileSink final : public ILogSink {
  public:
    explicit FileSink(const std::filesystem::path &file);
    ~FileSink() override;
    FileSink(const FileSink &) = delete;
    FileSink &operator=(const FileSink &) = delete;

    bool IsOpen() const { return file_ != nullptr; }
    void Write(Level level, std::string_view line) override;

  private:
    std::FILE *file_ = nullptr;
    std::mutex mutex_;
};

// Writes to the standard error stream.
class ConsoleSink final : public ILogSink {
  public:
    void Write(Level level, std::string_view line) override;
};

// Sends every line to several sinks.
class FanOutSink final : public ILogSink {
  public:
    void Add(std::shared_ptr<ILogSink> sink);
    void Write(Level level, std::string_view line) override;

  private:
    std::vector<std::shared_ptr<ILogSink>> sinks_;
};

// The process-wide sink. Set once at start-up, before other threads exist; null drops every line.
void SetSink(std::shared_ptr<ILogSink> sink);
void Write(Level level, std::string_view message);

template <typename... Args> void Debug(std::format_string<Args...> fmt, Args &&...args) {
    Write(Level::Debug, std::format(fmt, std::forward<Args>(args)...));
}
template <typename... Args> void Info(std::format_string<Args...> fmt, Args &&...args) {
    Write(Level::Info, std::format(fmt, std::forward<Args>(args)...));
}
template <typename... Args> void Warning(std::format_string<Args...> fmt, Args &&...args) {
    Write(Level::Warning, std::format(fmt, std::forward<Args>(args)...));
}
template <typename... Args> void Error(std::format_string<Args...> fmt, Args &&...args) {
    Write(Level::Error, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace infinity::core::log
