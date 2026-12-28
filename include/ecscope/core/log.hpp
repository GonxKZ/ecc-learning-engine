#pragma once

#ifndef ECSCOPE_CORE_LOG_HPP
#define ECSCOPE_CORE_LOG_HPP

#include <ecscope/core/types.hpp>

#include <atomic>
#include <chrono>
#include <ctime>
#include <format>
#include <iostream>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>

namespace ecscope::core {

// Log levels in order of severity
enum class LogLevel : u8 { Trace = 0, Debug = 1, Info = 2, Warn = 3, Error = 4, Fatal = 5 };

// Convert log level to string
constexpr std::string_view to_string(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Trace:
            return "TRACE";
        case LogLevel::Debug:
            return "DEBUG";
        case LogLevel::Info:
            return "INFO";
        case LogLevel::Warn:
            return "WARN";
        case LogLevel::Error:
            return "ERROR";
        case LogLevel::Fatal:
            return "FATAL";
        default:
            return "UNKNOWN";
    }
}

// ANSI color codes for console output
namespace colors {
constexpr const char* reset = "\033[0m";
constexpr const char* trace = "\033[37m";  // White
constexpr const char* debug = "\033[36m";  // Cyan
constexpr const char* info = "\033[32m";   // Green
constexpr const char* warn = "\033[33m";   // Yellow
constexpr const char* error = "\033[31m";  // Red
constexpr const char* fatal = "\033[35m";  // Magenta

constexpr const char* get_color(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Trace:
            return trace;
        case LogLevel::Debug:
            return debug;
        case LogLevel::Info:
            return info;
        case LogLevel::Warn:
            return warn;
        case LogLevel::Error:
            return error;
        case LogLevel::Fatal:
            return fatal;
        default:
            return reset;
    }
}
}  // namespace colors

// Where the messages go. The engine writes from several threads, so log() has
// to admit that.
class Logger {
public:
    virtual ~Logger() = default;
    virtual void log(LogLevel level, std::string_view message, std::string_view file, int line,
                     std::string_view func) = 0;
    virtual void set_level(LogLevel level) = 0;
    virtual LogLevel level() const = 0;
    virtual void flush() = 0;
};

// Writes the messages to the standard output, one per line.
class ConsoleLogger : public Logger {
private:
    std::atomic<LogLevel> min_level_{LogLevel::Info};
    bool use_colors_{true};
    std::mutex mutex_;

public:
    explicit ConsoleLogger(LogLevel level = LogLevel::Info, bool colors = true) noexcept
        : min_level_(level)
        , use_colors_(colors) {}

    void log(LogLevel level, std::string_view message, std::string_view file, int line,
             std::string_view func) override {
        if (level < min_level_) return;

        const auto filename = file.substr(file.find_last_of("/\\") + 1);

        std::lock_guard lock(mutex_);
        const std::tm now = local_time();
        char time[sizeof "00:00:00"];
        std::strftime(time, sizeof time, "%H:%M:%S", &now);

        // Each message is flushed, so that those before a crash are not lost.
        std::cout << std::format("{}[{}] [{}] {}:{} in {}(): {}{}", use_colors_ ? colors::get_color(level) : "", time,
                                 to_string(level), filename, line, func, message, use_colors_ ? colors::reset : "")
                  << '\n'
                  << std::flush;
    }

    void set_level(LogLevel level) override { min_level_ = level; }
    LogLevel level() const override { return min_level_; }

    void flush() override {
        std::lock_guard lock(mutex_);
        std::cout.flush();
    }

    void set_colors(bool enable) noexcept {
        std::lock_guard lock(mutex_);
        use_colors_ = enable;
    }

private:
    // std::localtime() would write over the date that the program is using.
    static std::tm local_time() {
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm result{};
#ifdef _WIN32
        localtime_s(&result, &now);
#else
        localtime_r(&now, &result);
#endif
        return result;
    }
};

// The logger in use. The reference is valid until the program ends.
Logger& get_logger() noexcept;

// Puts another logger in place of the current one, or the console one with
// nullptr. A logger that has been in use is never destroyed: another thread may
// still be writing to it, and global objects write messages when the program
// ends. If it keeps something to write, it has to write it in flush(), which is
// called on the logger that is replaced.
void set_logger(std::unique_ptr<Logger> logger);

// What the LOG_* macros call. The message is written as it is, so its braces
// are not a format.
inline void log_message(LogLevel level, std::string_view file, int line, std::string_view func,
                        std::string_view message) {
    Logger& logger = get_logger();
    if (level < logger.level()) return;
    logger.log(level, message, file, line, func);
    if (level == LogLevel::Fatal) logger.flush();
}

// With arguments, the text is a format for std::format and the compiler checks
// it.
template <typename First, typename... Rest>
void log_message(LogLevel level, std::string_view file, int line, std::string_view func,
                 std::format_string<First, Rest...> format, First&& first, Rest&&... rest) {
    if (level < get_logger().level()) return;
    log_message(level, file, line, func, std::format(format, std::forward<First>(first), std::forward<Rest>(rest)...));
}

}  // namespace ecscope::core

#define ECSCOPE_LOG(level, ...) \
    ::ecscope::core::log_message(::ecscope::core::LogLevel::level, __FILE__, __LINE__, __func__, __VA_ARGS__)

#define LOG_TRACE(...) ECSCOPE_LOG(Trace, __VA_ARGS__)
#define LOG_DEBUG(...) ECSCOPE_LOG(Debug, __VA_ARGS__)
#define LOG_INFO(...) ECSCOPE_LOG(Info, __VA_ARGS__)
#define LOG_WARN(...) ECSCOPE_LOG(Warn, __VA_ARGS__)
#define LOG_WARNING(...) ECSCOPE_LOG(Warn, __VA_ARGS__)
#define LOG_ERROR(...) ECSCOPE_LOG(Error, __VA_ARGS__)
#define LOG_FATAL(...) ECSCOPE_LOG(Fatal, __VA_ARGS__)

#endif  // ECSCOPE_CORE_LOG_HPP
