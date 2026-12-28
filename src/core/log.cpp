#include <ecscope/core/log.hpp>
#include <memory>

namespace ecscope::core {

// Global logger instance (thread-safe initialization)
Logger& get_logger() noexcept {
    static auto default_logger = std::make_unique<ConsoleLogger>(LogLevel::Info, true);
    static Logger* current_logger = default_logger.get();
    return *current_logger;
}

void set_logger(std::unique_ptr<Logger> logger) noexcept {
    // Note: This is a simplified implementation
    // In a real engine, you'd want proper thread-safe logger swapping
    static std::unique_ptr<Logger> stored_logger;
    stored_logger = std::move(logger);
    // For now, we'll just keep the default logger
    // In a more complete implementation, you'd update the global reference
}

} // namespace ecscope::core