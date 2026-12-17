#include "core/log/Log.h"

#include <chrono>
#include <cstdio>

namespace infinity::core::log {

namespace {

std::shared_ptr<ILogSink> g_sink;

std::string Timestamp() {
    const auto now = std::chrono::system_clock::now();
    return std::format("{:%Y-%m-%d %H:%M:%S}", std::chrono::floor<std::chrono::milliseconds>(now));
}

} // namespace

std::string_view LevelName(Level level) {
    switch (level) {
    case Level::Debug: return "debug";
    case Level::Info: return "info";
    case Level::Warning: return "warning";
    case Level::Error: return "error";
    }
    return "?";
}

FileSink::FileSink(const std::filesystem::path &file) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
#ifdef _WIN32
    file_ = _wfopen(file.c_str(), L"ab");
#else
    file_ = std::fopen(file.c_str(), "ab");
#endif
}

FileSink::~FileSink() {
    if (file_) std::fclose(file_);
}

void FileSink::Write(Level, std::string_view line) {
    if (!file_) return;
    const std::lock_guard lock(mutex_);
    std::fwrite(line.data(), 1, line.size(), file_);
    std::fputc('\n', file_);
    std::fflush(file_);
}

void ConsoleSink::Write(Level, std::string_view line) {
    std::fwrite(line.data(), 1, line.size(), stderr);
    std::fputc('\n', stderr);
}

void FanOutSink::Add(std::shared_ptr<ILogSink> sink) {
    if (sink) sinks_.push_back(std::move(sink));
}

void FanOutSink::Write(Level level, std::string_view line) {
    for (const auto &sink : sinks_) sink->Write(level, line);
}

void SetSink(std::shared_ptr<ILogSink> sink) { g_sink = std::move(sink); }

void Write(Level level, std::string_view message) {
    if (!g_sink) return;
    g_sink->Write(level, std::format("{} [{}] {}", Timestamp(), LevelName(level), message));
}

} // namespace infinity::core::log
