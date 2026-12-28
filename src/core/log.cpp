#include <ecscope/core/log.hpp>

#include <vector>

namespace ecscope::core {

namespace {

struct Loggers {
    ConsoleLogger console;
    std::mutex mutex;  // Protects others.
    std::vector<std::unique_ptr<Logger>> others;
    std::atomic<Logger*> current{&console};
};

Loggers& loggers() noexcept {
    // The object is never destroyed, for the reasons that set_logger() gives.
    static Loggers& instance = *new Loggers;
    return instance;
}

} // namespace

Logger& get_logger() noexcept {
    return *loggers().current.load();
}

void set_logger(std::unique_ptr<Logger> logger) {
    Loggers& all = loggers();
    const std::lock_guard lock(all.mutex);
    Logger* next = &all.console;
    if (logger) next = all.others.emplace_back(std::move(logger)).get();
    all.current.exchange(next)->flush();
}

} // namespace ecscope::core
