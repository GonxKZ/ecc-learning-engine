#include <ecscope/core/log.hpp>

#include <ecscope/core/id.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <memory>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using ecscope::core::ConsoleLogger;
using ecscope::core::EntityID;
using ecscope::core::get_logger;
using ecscope::core::Logger;
using ecscope::core::LogLevel;
using ecscope::core::set_logger;

struct Message {
    LogLevel level;
    std::string text;
    std::string file;
    int line;
    std::string function;
};

// Keeps the messages in memory.
class RecordingLogger final : public Logger {
public:
    std::vector<Message> messages;
    int flushes = 0;

    void log(LogLevel level, std::string_view message, std::string_view file, int line,
             std::string_view func) override {
        messages.push_back({level, std::string(message), std::string(file), line, std::string(func)});
    }
    void set_level(LogLevel level) override { level_ = level; }
    LogLevel level() const override { return level_; }
    void flush() override { ++flushes; }

private:
    LogLevel level_ = LogLevel::Trace;
};

// Puts a RecordingLogger in place of the console one during each test.
class Log : public testing::Test {
protected:
    Log() {
        auto logger = std::make_unique<RecordingLogger>();
        recorded = logger.get();
        set_logger(std::move(logger));
    }
    ~Log() override { set_logger(nullptr); }

    std::string last_text() const { return recorded->messages.empty() ? "" : recorded->messages.back().text; }

    RecordingLogger* recorded;
};

TEST_F(Log, FillsOneArgument) {
    LOG_INFO("{} entities", 3);
    EXPECT_EQ(last_text(), "3 entities");
}

TEST_F(Log, FillsThreeArgumentsOfDifferentTypes) {
    LOG_INFO("{} has {} components: {}", "Player", 2, true);
    EXPECT_EQ(last_text(), "Player has 2 components: true");
}

TEST_F(Log, FollowsTheFormatSpecifiers) {
    LOG_INFO("{:.2f}% of {:>5} at {:#x}", 12.5, 42, 255);
    EXPECT_EQ(last_text(), "12.50% of    42 at 0xff");
}

TEST_F(Log, LeavesATextWithoutArgumentsAsItIs) {
    LOG_INFO("no arguments, {} and {:.2f} stay");
    EXPECT_EQ(last_text(), "no arguments, {} and {:.2f} stay");

    const std::string text = "archetype {Position, Velocity}";
    LOG_INFO(text);
    EXPECT_EQ(last_text(), "archetype {Position, Velocity}");
}

TEST_F(Log, DoesNotLookForFormatInsideTheArguments) {
    LOG_INFO("{} and {}", "{}", 2);
    EXPECT_EQ(last_text(), "{} and 2");
}

TEST_F(Log, WritesAnEntityWithItsIndexAndItsGeneration) {
    LOG_INFO("destroyed {}", EntityID(7, 3));
    EXPECT_EQ(last_text(), "destroyed EntityID(7:3)");
}

TEST_F(Log, EachMacroHasItsLevel) {
    LOG_TRACE("trace");
    LOG_DEBUG("debug");
    LOG_INFO("info");
    LOG_WARN("warn");
    LOG_WARNING("warning");
    LOG_ERROR("error");
    LOG_FATAL("fatal");

    std::vector<std::pair<LogLevel, std::string>> received;
    for (const Message& message : recorded->messages) received.emplace_back(message.level, message.text);
    const std::vector<std::pair<LogLevel, std::string>> expected = {
        {LogLevel::Trace, "trace"},  {LogLevel::Debug, "debug"}, {LogLevel::Info, "info"},   {LogLevel::Warn, "warn"},
        {LogLevel::Warn, "warning"}, {LogLevel::Error, "error"}, {LogLevel::Fatal, "fatal"},
    };
    EXPECT_EQ(received, expected);
}

TEST_F(Log, SaysWhereEachMessageComesFrom) {
    const int line_above = __LINE__;
    LOG_INFO("here");

    ASSERT_EQ(recorded->messages.size(), 1u);
    EXPECT_TRUE(recorded->messages[0].file.ends_with("log_test.cpp")) << recorded->messages[0].file;
    EXPECT_EQ(recorded->messages[0].line, line_above + 1);
    EXPECT_EQ(recorded->messages[0].function, "TestBody");
}

TEST_F(Log, DropsTheMessagesBelowTheLevel) {
    get_logger().set_level(LogLevel::Warn);

    LOG_INFO("dropped");
    LOG_INFO("dropped {}", 1);
    LOG_WARN("kept");

    ASSERT_EQ(recorded->messages.size(), 1u);
    EXPECT_EQ(last_text(), "kept");
}

TEST_F(Log, AFatalMessageIsFlushed) {
    LOG_ERROR("an error is not");
    EXPECT_EQ(recorded->flushes, 0);
    LOG_FATAL("the end");
    EXPECT_EQ(recorded->flushes, 1);
}

TEST_F(Log, AReplacedLoggerReceivesNothingElse) {
    LOG_INFO("for the first");
    auto second = std::make_unique<RecordingLogger>();
    const RecordingLogger& second_logger = *second;
    set_logger(std::move(second));
    LOG_INFO("for the second");

    ASSERT_EQ(recorded->messages.size(), 1u);
    EXPECT_EQ(recorded->messages[0].text, "for the first");
    ASSERT_EQ(second_logger.messages.size(), 1u);
    EXPECT_EQ(second_logger.messages[0].text, "for the second");
}

// Counts the messages, from any thread.
class CountingLogger final : public Logger {
public:
    explicit CountingLogger(std::atomic<int>& count)
        : count_(count) {}
    void log(LogLevel, std::string_view, std::string_view, int, std::string_view) override { ++count_; }
    void set_level(LogLevel) override {}
    LogLevel level() const override { return LogLevel::Trace; }
    void flush() override {}

private:
    std::atomic<int>& count_;
};

TEST(Logger, CanBeReplacedWhileOtherThreadsWrite) {
    std::atomic<int> count = 0;
    set_logger(std::make_unique<CountingLogger>(count));

    std::vector<std::thread> writers;
    for (int i = 0; i < 3; ++i) {
        writers.emplace_back([] {
            for (int message = 0; message < 1000; ++message) LOG_INFO("message {}", message);
        });
    }
    for (int i = 0; i < 100; ++i) set_logger(std::make_unique<CountingLogger>(count));
    for (std::thread& writer : writers) writer.join();
    set_logger(nullptr);

    EXPECT_EQ(count, 3000);
}

// Writes to the standard error, which is what a death test can see.
class StandardErrorLogger final : public Logger {
public:
    void log(LogLevel, std::string_view message, std::string_view, int, std::string_view) override {
        std::cerr << message << '\n';
    }
    void set_level(LogLevel) override {}
    LogLevel level() const override { return LogLevel::Trace; }
    void flush() override {}
};

// The memory tracker and the global registry are like this one: they write a
// message when the program ends and they are destroyed.
struct WritesWhenDestroyed {
    bool active = false;
    ~WritesWhenDestroyed() {
        if (active) LOG_INFO("the last message");
    }
} global_object;

TEST(LoggerDeathTest, StillWorksWhenTheGlobalObjectsAreDestroyed) {
    const auto end_the_program = [] {
        set_logger(std::make_unique<StandardErrorLogger>());
        global_object.active = true;
        std::exit(0);  // NOLINT(concurrency-mt-unsafe): it is the only thread.
    };
    EXPECT_EXIT(end_the_program(), testing::ExitedWithCode(0), "the last message");
}

// What std::cout receives while it is alive.
class CapturedOutput {
public:
    CapturedOutput()
        : previous_(std::cout.rdbuf(captured_.rdbuf())) {}
    ~CapturedOutput() { std::cout.rdbuf(previous_); }
    CapturedOutput(const CapturedOutput&) = delete;
    CapturedOutput& operator=(const CapturedOutput&) = delete;
    std::string text() const { return captured_.str(); }

private:
    std::ostringstream captured_;
    std::streambuf* previous_;
};

TEST(ConsoleLogger, WritesTheTimeTheLevelThePlaceAndTheMessage) {
    const CapturedOutput output;
    ConsoleLogger logger(LogLevel::Info, false);

    logger.log(LogLevel::Warn, "low memory", "/home/someone/src/arena.cpp", 42, "allocate");
    logger.log(LogLevel::Debug, "below the level", "arena.cpp", 43, "allocate");

    const std::regex expected(R"(\[\d\d:\d\d:\d\d\] \[WARN\] arena\.cpp:42 in allocate\(\): low memory\n)");
    EXPECT_TRUE(std::regex_match(output.text(), expected)) << output.text();
}

// std::localtime() gives everybody the same object, so a logger that calls it
// changes the date that another part of the program has just asked for.
TEST(ConsoleLogger, DoesNotChangeTheDateThatTheProgramIsUsing) {
    const std::time_t september_2001 = 1'000'000'000;
    const std::tm* date = std::localtime(&september_2001);  // NOLINT(concurrency-mt-unsafe)
    ASSERT_NE(date, nullptr);
    const CapturedOutput output;
    ConsoleLogger logger;

    logger.log(LogLevel::Info, "now", "main.cpp", 1, "main");

    EXPECT_EQ(date->tm_year + 1900, 2001);
}

TEST(ConsoleLogger, IsTheOneThereIsUntilAnotherOneIsSet) {
    const CapturedOutput output;

    LOG_INFO("{} plus {} is {}", 1, 1, 2);

    EXPECT_NE(output.text().find("1 plus 1 is 2"), std::string::npos) << output.text();
}

}  // namespace
