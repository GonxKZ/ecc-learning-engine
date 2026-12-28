#include <ecscope/core/time.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <thread>
#include <utility>

namespace {

using namespace ecscope::core;
using namespace std::chrono_literals;

TEST(Time, ConvertsBetweenUnits) {
    EXPECT_DOUBLE_EQ(Time::to_seconds(100ms), 0.1);
    EXPECT_DOUBLE_EQ(Time::to_milliseconds(100ms), 100.0);
    EXPECT_DOUBLE_EQ(Time::to_microseconds(2500ns), 2.5);
    EXPECT_EQ(Time::to_nanoseconds(3us), 3000u);

    EXPECT_EQ(Time::from_seconds(0.5), 500ms);
    EXPECT_EQ(Time::from_milliseconds(2.5), 2500us);
    EXPECT_EQ(Time::from_microseconds(2.0), 2us);
}

TEST(Time, SecondsOfTheProgramOnlyGoForward) {
    const f64 before = get_time_seconds();
    std::this_thread::sleep_for(10ms);
    const f64 after = get_time_seconds();

    EXPECT_GE(before, 0.0);
    EXPECT_GE(after - before, 0.010);
}

TEST(Timer, CountsFromItsLastStart) {
    Timer timer;
    std::this_thread::sleep_for(200ms);
    const f64 with_the_wait = timer.elapsed_milliseconds();
    timer.restart();

    EXPECT_GE(with_the_wait, 200.0);
    EXPECT_LT(timer.elapsed_milliseconds(), with_the_wait);
}

TEST(ScopeTimer, WritesTheTimeWhenItsScopeEnds) {
    f64 milliseconds = -1.0;
    {
        ScopeTimer first(&milliseconds);
        const ScopeTimer second = std::move(first);
        std::this_thread::sleep_for(10ms);
        EXPECT_EQ(milliseconds, -1.0);
    }
    EXPECT_GE(milliseconds, 9.0);
}

TEST(DeltaTime, SmoothingGoesFromNothingToEverything) {
    DeltaTime frame;
    EXPECT_DOUBLE_EQ(frame.delta_seconds(), 1.0 / 60.0);

    frame.set_smoothing_factor(-1.0);  // Out of range: it becomes 0.
    std::this_thread::sleep_for(30ms);
    frame.update();
    EXPECT_DOUBLE_EQ(frame.delta_seconds(), 1.0 / 60.0);
    EXPECT_GE(frame.raw_delta_seconds(), 0.029);

    frame.set_smoothing_factor(2.0);  // It becomes 1.
    frame.update();
    EXPECT_DOUBLE_EQ(frame.delta_seconds(), frame.raw_delta_seconds());
}

TEST(FrameLimiter, WaitsForWhatIsLeftOfTheFrame) {
    const Timer timer;
    FrameLimiter limiter(5.0);  // frames per second
    limiter.limit();

    EXPECT_GE(timer.elapsed_milliseconds(), 200.0);
    EXPECT_FALSE(limiter.should_update());
}

}  // namespace
