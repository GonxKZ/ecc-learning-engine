#pragma once

#include <ecscope/core/log.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// What the tests of the allocators share.
namespace test {

inline bool is_aligned(const void* pointer, std::size_t alignment) {
    return reinterpret_cast<std::uintptr_t>(pointer) % alignment == 0;
}

// A piece of memory filled with one value. If two blocks overlapped, writing
// one would change the content of the other.
struct Block {
    unsigned char* start = nullptr;
    std::size_t size = 0;
    unsigned char content = 0;
};

inline Block fill(void* start, std::size_t size, std::size_t content) {
    const Block block{static_cast<unsigned char*>(start), size, static_cast<unsigned char>(content)};
    std::memset(block.start, block.content, block.size);
    return block;
}

inline bool keeps_its_content(const Block& block) {
    return std::all_of(block.start, block.start + block.size,
                       [&block](unsigned char byte) { return byte == block.content; });
}

// Keeps the warnings and errors that are logged while it exists.
class LoggedProblems {
public:
    LoggedProblems() {
        auto logger = std::make_unique<Recorder>();
        recorder_ = logger.get();
        ecscope::core::set_logger(std::move(logger));
    }
    ~LoggedProblems() { ecscope::core::set_logger(nullptr); }
    LoggedProblems(const LoggedProblems&) = delete;
    LoggedProblems& operator=(const LoggedProblems&) = delete;

    std::size_t count() const { return texts().size(); }
    bool mention(std::string_view words) const {
        const std::vector<std::string> all = texts();
        return std::any_of(all.begin(), all.end(),
                           [words](const std::string& text) { return text.find(words) != std::string::npos; });
    }

private:
    class Recorder final : public ecscope::core::Logger {
    public:
        void log(ecscope::core::LogLevel, std::string_view message, std::string_view, int, std::string_view) override {
            const std::lock_guard lock(mutex);
            texts.emplace_back(message);
        }
        void set_level(ecscope::core::LogLevel) override {}
        ecscope::core::LogLevel level() const override { return ecscope::core::LogLevel::Warn; }
        void flush() override {}

        std::mutex mutex;
        std::vector<std::string> texts;
    };

    std::vector<std::string> texts() const {
        const std::lock_guard lock(recorder_->mutex);
        return recorder_->texts;
    }

    Recorder* recorder_;
};

}  // namespace test
