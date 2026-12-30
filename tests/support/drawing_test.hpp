#pragma once

// What the tests that draw have in common.

#include <ecscope/core/log.hpp>
#include <ecscope/graphics/device.hpp>
#include <ecscope/graphics/window.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ecscope::tests {

// Keeps the warnings and the errors of the engine and of OpenGL.
class ProblemLog : public core::Logger {
public:
    void log(core::LogLevel level, std::string_view message, std::string_view, int, std::string_view) override {
        if (level < core::LogLevel::Warn) return;
        std::lock_guard lock(mutex_);
        problems_.emplace_back(message);
    }
    void set_level(core::LogLevel) override {}
    core::LogLevel level() const override { return core::LogLevel::Warn; }
    void flush() override {}

    std::vector<std::string> take() {
        std::lock_guard lock(mutex_);
        return std::exchange(problems_, {});
    }

private:
    std::mutex mutex_;
    std::vector<std::string> problems_;
};

// Gives each test a hidden window and its device. Without a screen the test is
// skipped, or fails if ECSCOPE_REQUIRE_DISPLAY is 1. It also fails if anything
// that the test did not take from the log was written there.
class DrawingTest : public ::testing::Test {
protected:
    // The width and the height are different, to notice if they are swapped.
    static constexpr graphics::Size window_size{160, 120};

    explicit DrawingTest(graphics::Size size = window_size)
        : size_(size) {}

    static graphics::GraphicsResult<std::shared_ptr<graphics::Window>> create_window(
        graphics::Size size = window_size) {
        return graphics::Window::create(
            {.title = "ECScope tests", .width = size.width, .height = size.height, .visible = false, .debug = true});
    }

    void SetUp() override {
        take_problems();
        auto window = create_window(size_);
        if (window.is_err()) {
            const graphics::GraphicsError& error = window.unwrap_err();
            // Nobody changes the environment meanwhile.
            const char* required = std::getenv("ECSCOPE_REQUIRE_DISPLAY");  // NOLINT(concurrency-mt-unsafe)
            if (error.kind == graphics::ErrorKind::NoDisplay && (!required || std::string_view(required) != "1")) {
                GTEST_SKIP() << error.message;
            }
            FAIL() << error.message;
        }
        window_ = std::move(window).unwrap();
        ASSERT_EQ(window_->framebuffer_size(), size_);
        auto device = graphics::Device::create(window_);
        ASSERT_TRUE(device.is_ok()) << device.unwrap_err().message;
        device_ = std::move(device).unwrap();
    }

    void TearDown() override {
        close();
        for (const std::string& problem : take_problems()) {
            ADD_FAILURE() << "Written in the log: " << problem;
        }
    }

    // For what comes after the window.
    void close() {
        device_.reset();
        window_.reset();
    }

    graphics::Device& device() { return *device_; }
    const std::shared_ptr<graphics::Device>& shared_device() { return device_; }
    const std::shared_ptr<graphics::Window>& window() { return window_; }

    // The system and the graphics card answer when they can, and what has not
    // come in ten seconds will not.
    template <typename Condition, typename Function>
    static void repeat_until(Condition&& condition, Function&& function) {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!condition() && std::chrono::steady_clock::now() < limit) function();
    }

    // What has been written in the log since the last time.
    static std::vector<std::string> take_problems() {
        // The engine keeps the loggers until the program ends.
        static ProblemLog* const log = [] {
            auto owned = std::make_unique<ProblemLog>();
            ProblemLog* const pointer = owned.get();
            core::set_logger(std::move(owned));
            return pointer;
        }();
        return log->take();
    }

private:
    graphics::Size size_;
    std::shared_ptr<graphics::Window> window_;
    std::shared_ptr<graphics::Device> device_;
};

}  // namespace ecscope::tests
