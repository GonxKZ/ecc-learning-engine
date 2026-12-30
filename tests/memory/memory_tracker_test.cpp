#include <ecscope/memory/memory_tracker.hpp>

#include <gtest/gtest.h>

#include "block.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using namespace ecscope::memory;
using ecscope::core::KB;
using test::LoggedProblems;

constexpr std::size_t largest_size = std::numeric_limits<std::size_t>::max();

// The tracker never reads the memory that it tracks, so any number can be an
// address.
// NOLINTNEXTLINE(performance-no-int-to-ptr): nobody reads what is there.
void* address(std::uint64_t number) { return reinterpret_cast<void*>(static_cast<std::uintptr_t>(number)); }

void allocate(void* start, std::size_t size, std::size_t actual_size = 0,
              AllocationCategory category = AllocationCategory::Physics_Bodies) {
    tracker::track_alloc(start, size, actual_size, 8, category, AllocatorType::Pool, "test", 1, "body");
}
void deallocate(void* start) { tracker::track_dealloc(start, AllocatorType::Pool, "test", 1); }

CategoryStats bodies() { return MemoryTracker::instance().get_category_stats(AllocationCategory::Physics_Bodies); }
CategoryStats total() { return MemoryTracker::instance().get_global_stats().total; }

// The tracker is one for the whole program, so each test starts it again.
class Tracker : public testing::Test {
protected:
    Tracker() { restart(TrackerConfig()); }
    ~Tracker() override { restart(TrackerConfig()); }

    static void restart(const TrackerConfig& config) {
        TrackerConfig silent;
        silent.enable_leak_detection = false;
        MemoryTracker::initialize(silent);
        MemoryTracker::shutdown();
        MemoryTracker::initialize(config);
    }

    MemoryTracker& tracker_ = MemoryTracker::instance();
    std::byte memory_[256];
};

TEST_F(Tracker, CountsTheMemoryOfEachCategory) {
    allocate(&memory_[0], 30, 32);
    allocate(&memory_[32], 60, 64);
    allocate(&memory_[96], 8, 8, AllocationCategory::Audio_Buffers);
    EXPECT_EQ(bodies().current_allocations, 2u);
    EXPECT_EQ(bodies().current_allocated, 96u);
    EXPECT_EQ(total().current_allocated, 104u);

    deallocate(&memory_[0]);
    EXPECT_EQ(bodies().current_allocations, 1u);
    EXPECT_EQ(bodies().current_allocated, 64u);

    deallocate(&memory_[32]);
    EXPECT_EQ(bodies().current_allocated, 0u);
    EXPECT_EQ(bodies().peak_allocated, 96u);
    EXPECT_EQ(bodies().peak_allocations, 2u);
    EXPECT_EQ(bodies().total_allocations, 2u);
    EXPECT_EQ(bodies().total_allocated, 96u);
    EXPECT_EQ(total().current_allocations, 1u);

    const std::vector<CategoryStats> used = tracker_.get_all_category_stats();
    ASSERT_EQ(used.size(), 2u);
    EXPECT_EQ(used[0].category, AllocationCategory::Audio_Buffers);
    EXPECT_EQ(used[1].category, AllocationCategory::Physics_Bodies);
}

TEST_F(Tracker, CountsAsWasteOnlyThePaddingOfWhatIsAlive) {
    allocate(&memory_[0], 30, 32);
    allocate(&memory_[32], 90, 96);
    EXPECT_EQ(bodies().alignment_waste, 8u);
    EXPECT_EQ(bodies().waste_ratio(), 8.0 / 128.0);
    EXPECT_EQ(bodies().average_requested(), 60.0);
    EXPECT_EQ(bodies().min_requested, 30u);
    EXPECT_EQ(bodies().max_requested, 90u);

    deallocate(&memory_[32]);
    EXPECT_EQ(bodies().alignment_waste, 2u);

    // What it takes cannot be less than what was asked for.
    allocate(&memory_[32], 90, 10);
    EXPECT_EQ(bodies().alignment_waste, 2u);
    EXPECT_EQ(bodies().current_allocated, 122u);
}

TEST_F(Tracker, DescribesWhatIsAllocatedNow) {
    allocate(&memory_[0], 30, 32);

    const auto active = tracker_.get_active_allocations();
    ASSERT_EQ(active.size(), 1u);
    EXPECT_EQ(active[0].address, &memory_[0]);
    EXPECT_EQ(active[0].size, 30u);
    EXPECT_EQ(active[0].actual_size, 32u);
    EXPECT_EQ(active[0].category, AllocationCategory::Physics_Bodies);
    EXPECT_EQ(active[0].allocator_type, AllocatorType::Pool);
    EXPECT_STREQ(active[0].allocator_name, "test");
    EXPECT_STREQ(active[0].tag, "body");
    EXPECT_EQ(active[0].thread_id, std::this_thread::get_id());
    EXPECT_TRUE(active[0].is_active);

    deallocate(&memory_[0]);
    EXPECT_TRUE(tracker_.get_active_allocations().empty());
}

// The names belong to allocators that may die before anyone asks.
TEST_F(Tracker, KeepsACopyOfTheNames) {
    {
        std::string name = "an allocator with a long name";
        tracker::track_alloc(&memory_[0], 8, 8, 8, AllocationCategory::Unknown, AllocatorType::Arena, name.c_str(), 1);
        name.assign(name.size(), '-');
    }
    EXPECT_STREQ(tracker_.get_active_allocations()[0].allocator_name, "an allocator with a long name");
}

TEST_F(Tracker, FindsTheAllocationsByCategoryAndBySize) {
    allocate(&memory_[0], 10);
    allocate(&memory_[16], 20);
    allocate(&memory_[48], 30, 0, AllocationCategory::Audio_Buffers);

    EXPECT_EQ(tracker_.get_allocations_by_category(AllocationCategory::Physics_Bodies).size(), 2u);
    EXPECT_EQ(tracker_.get_allocations_by_category(AllocationCategory::UI_Widgets).size(), 0u);
    EXPECT_EQ(tracker_.get_allocations_by_size_range(20, 30).size(), 2u);
    EXPECT_EQ(tracker_.get_allocations_by_size_range(11, 19).size(), 0u);
}

TEST_F(Tracker, IgnoresWhatTheConfigurationLeavesOut) {
    TrackerConfig config;
    config.min_tracked_size = 16;
    config.max_tracked_size = 64;
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 8, 8);
    allocate(&memory_[0], 65, 65);
    EXPECT_EQ(bodies().total_allocations, 0u);

    config = TrackerConfig();
    config.ignored_categories.insert(AllocationCategory::Physics_Bodies);
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 32, 32);
    EXPECT_EQ(bodies().total_allocations, 0u);

    config = TrackerConfig();
    config.enable_tracking = false;
    MemoryTracker::initialize(config);
    EXPECT_FALSE(tracker::is_enabled());
    allocate(&memory_[0], 32, 32);
    EXPECT_EQ(bodies().total_allocations, 0u);

    EXPECT_FALSE(tracker_.get_config().enable_tracking);
    tracker_.enable_tracking();
    allocate(&memory_[0], 32, 32);
    EXPECT_EQ(bodies().total_allocations, 1u);
}

// Otherwise, what is released in the meantime would look alive forever.
TEST_F(Tracker, FollowsTheReleasesWhileItIsDisabled) {
    allocate(&memory_[0], 8);
    tracker_.disable_tracking();

    allocate(&memory_[8], 8);
    deallocate(&memory_[0]);

    EXPECT_EQ(total().current_allocations, 0u);
    EXPECT_EQ(total().total_allocations, 1u);
}

TEST_F(Tracker, FollowsThePartThatIsAskedFor) {
    const auto tracked_of_a_hundred = [](double rate) {
        TrackerConfig config;
        config.sampling_rate = rate;
        restart(config);
        for (std::uint64_t i = 1; i <= 100; ++i) allocate(address(i * 64), 8);
        return total().total_allocations;
    };

    EXPECT_EQ(tracked_of_a_hundred(1.0), 100u);
    EXPECT_EQ(tracked_of_a_hundred(0.25), 25u);
    EXPECT_EQ(tracked_of_a_hundred(0.75), 75u);
    EXPECT_EQ(tracked_of_a_hundred(0.0), 0u);
    EXPECT_EQ(tracked_of_a_hundred(7.0), 100u);
    EXPECT_EQ(tracked_of_a_hundred(std::numeric_limits<double>::quiet_NaN()), 0u);
}

TEST_F(Tracker, CountsAnAllocationOfZeroBytes) {
    allocate(&memory_[0], 0);
    EXPECT_EQ(bodies().current_allocations, 1u);
    EXPECT_EQ(bodies().current_allocated, 0u);
    EXPECT_EQ(bodies().waste_ratio(), 0.0);

    deallocate(&memory_[0]);
    EXPECT_EQ(bodies().current_allocations, 0u);
}

TEST_F(Tracker, IgnoresTheReleaseOfWhatItDoesNotKnow) {
    allocate(&memory_[0], 8);

    allocate(nullptr, 8);
    deallocate(nullptr);
    deallocate(&memory_[100]);
    deallocate(&memory_[1]);
    EXPECT_EQ(total().current_allocations, 1u);

    deallocate(&memory_[0]);
    deallocate(&memory_[0]);
    EXPECT_EQ(total().current_allocations, 0u);
    EXPECT_EQ(total().current_allocated, 0u);
}

TEST_F(Tracker, AnAddressIsOnlyInOneAllocation) {
    allocate(&memory_[0], 1024);
    allocate(&memory_[0], 2048);

    EXPECT_EQ(total().current_allocations, 1u);
    EXPECT_EQ(total().current_allocated, 2048u);
    EXPECT_EQ(total().total_allocations, 2u);
    ASSERT_EQ(tracker_.get_freed_allocations().size(), 1u);
    EXPECT_EQ(tracker_.get_freed_allocations()[0].size, 1024u);

    deallocate(&memory_[0]);
    EXPECT_EQ(total().current_allocated, 0u);
}

// The program has forgotten to say that it released the first one.
TEST_F(Tracker, AnAddressThatIsGivenAgainWasReleasedAlsoIfTheNewAllocationIsIgnored) {
    TrackerConfig config;
    config.max_tracked_size = 1024;
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 1024);
    allocate(&memory_[0], 2048);

    EXPECT_EQ(total().current_allocations, 0u);
    EXPECT_EQ(total().current_allocated, 0u);
    EXPECT_EQ(tracker_.get_freed_allocations().size(), 1u);

    // While it is disabled, all of them are ignored.
    allocate(&memory_[0], 1024);
    tracker_.disable_tracking();
    allocate(&memory_[0], 1024);
    EXPECT_EQ(total().current_allocations, 0u);
    EXPECT_EQ(total().total_allocations, 2u);
}

TEST_F(Tracker, LeavesOutWhatItCannotCount) {
    allocate(address(0x1000), largest_size / 2);
    allocate(address(0x2000), largest_size / 2);
    EXPECT_EQ(total().current_allocated, largest_size - 1);

    allocate(address(0x3000), 2);
    EXPECT_EQ(total().current_allocated, largest_size - 1);
    EXPECT_EQ(total().current_allocations, 2u);
    EXPECT_EQ(tracker_.get_global_stats().untracked_allocations, 1u);

    for (const std::uint64_t start : {0x3000u, 0x2000u, 0x1000u}) deallocate(address(start));
    EXPECT_EQ(total().current_allocated, 0u);
    EXPECT_EQ(total().current_allocations, 0u);

    // What has been allocated in all stops at the largest number.
    allocate(address(0x1000), 100);
    EXPECT_EQ(total().total_allocated, largest_size);
}

TEST_F(Tracker, RemembersALimitedNumberOfAllocations) {
    TrackerConfig config;
    config.max_tracked_allocations = 100;
    config.max_freed_allocations = 10;
    MemoryTracker::initialize(config);

    for (std::uint64_t i = 1; i <= 150; ++i) allocate(address(i * 64), i);
    EXPECT_EQ(total().current_allocations, 100u);
    EXPECT_EQ(tracker_.get_global_stats().untracked_allocations, 50u);

    for (std::uint64_t i = 1; i <= 150; ++i) deallocate(address(i * 64));
    EXPECT_EQ(total().current_allocations, 0u);
    const auto freed = tracker_.get_freed_allocations();
    ASSERT_EQ(freed.size(), 10u);
    for (std::size_t i = 0; i < freed.size(); ++i) {
        EXPECT_EQ(freed[i].size, 91 + i);
        EXPECT_FALSE(freed[i].is_active);
        EXPECT_GE(freed[i].deallocation_time, freed[i].allocation_time);
    }
}

TEST_F(Tracker, StartsToCountAgainWithoutForgettingWhatIsAlive) {
    allocate(&memory_[0], 30, 32);
    allocate(&memory_[32], 60, 64);
    deallocate(&memory_[32]);

    tracker_.reset_all_stats();

    EXPECT_EQ(bodies().total_allocations, 1u);
    EXPECT_EQ(bodies().peak_allocated, 32u);
    EXPECT_EQ(bodies().max_requested, 30u);
    EXPECT_EQ(tracker_.get_size_distribution().total_allocations, 1u);
    EXPECT_TRUE(tracker_.get_freed_allocations().empty());
    EXPECT_TRUE(tracker_.get_allocation_timeline().empty());
    deallocate(&memory_[0]);
    EXPECT_EQ(bodies().current_allocated, 0u);
}

TEST_F(Tracker, EachSizeIsInOneBucket) {
    for (std::uint64_t size = 0; size <= 33; ++size) allocate(address((size + 1) * 64), size);
    allocate(address(0x10000), std::size_t{1} << 40);

    const SizeDistribution sizes = tracker_.get_size_distribution();

    EXPECT_EQ(sizes.total_allocations, 35u);
    std::uint64_t counted = 0;
    double percentages = 0;
    for (std::size_t i = 0; i < SizeDistribution::BUCKET_COUNT; ++i) {
        const SizeDistribution::Bucket& bucket = sizes.buckets[i];
        EXPECT_EQ(bucket.min_size, i == 0 ? 0 : sizes.buckets[i - 1].max_size + 1);
        if (bucket.max_size <= 31) {
            EXPECT_EQ(bucket.allocation_count, bucket.max_size - bucket.min_size + 1);
        }
        counted += bucket.allocation_count;
        percentages += bucket.percentage;
    }
    EXPECT_EQ(counted, 35u);
    EXPECT_NEAR(percentages, 100.0, 1e-9);
    EXPECT_EQ(sizes.buckets.back().max_size, largest_size);
    EXPECT_EQ(sizes.buckets.back().total_bytes, std::size_t{1} << 40);
}

TEST_F(Tracker, TheTimelineHasEverythingThatHappened) {
    allocate(&memory_[0], 30, 32);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    allocate(&memory_[32], 60, 64);
    deallocate(&memory_[0]);

    const std::vector<TimeSlot> timeline = tracker_.get_allocation_timeline();

    ASSERT_GE(timeline.size(), 2u);
    TimeSlot sum;
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        sum.allocations += timeline[i].allocations;
        sum.deallocations += timeline[i].deallocations;
        sum.bytes_allocated += timeline[i].bytes_allocated;
        sum.bytes_deallocated += timeline[i].bytes_deallocated;
        sum.peak_usage = std::max(sum.peak_usage, timeline[i].peak_usage);
        EXPECT_NEAR(timeline[i].end_time - timeline[i].start_time, 0.1, 1e-9);
        if (i > 0) {
            EXPECT_GT(timeline[i].start_time, timeline[i - 1].start_time);
        }
    }
    EXPECT_EQ(sum.allocations, 2u);
    EXPECT_EQ(sum.deallocations, 1u);
    EXPECT_EQ(sum.bytes_allocated, 96u);
    EXPECT_EQ(sum.bytes_deallocated, 32u);
    EXPECT_EQ(sum.peak_usage, 96u);
    EXPECT_EQ(timeline.front().peak_usage, 32u);
}

// What was alive when the slot started is also a peak.
TEST_F(Tracker, ThePeakOfASlotHasWhatIsReleasedInIt) {
    allocate(&memory_[0], 64);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    deallocate(&memory_[0]);

    EXPECT_EQ(tracker_.get_allocation_timeline().back().peak_usage, 64u);
}

TEST_F(Tracker, WhatHappenedCountsLessAsTimeGoesBy) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 32);
    tracker::track_access(&memory_[0], 4);
    const double temperature = tracker_.get_memory_heat_map().at(0).temperature;
    const std::size_t predicted = tracker_.predict_future_usage(1000.0);

    std::this_thread::sleep_for(std::chrono::milliseconds(150));

    // Nobody has used it again, and the same bytes have taken longer.
    EXPECT_LT(tracker_.get_memory_heat_map().at(0).temperature, temperature);
    EXPECT_LT(tracker_.predict_future_usage(1000.0), predicted);
}

TEST_F(Tracker, PredictsThatTheMemoryGoesOnChangingAtTheSamePace) {
    allocate(address(0x1000), 1000);
    EXPECT_GT(tracker_.predict_future_usage(1000.0), 1000u);
    EXPECT_EQ(tracker_.predict_future_usage(0.0), 1000u);

    // From here on it only goes down, and it cannot go below nothing.
    tracker_.reset_all_stats();
    allocate(address(0x2000), 10);
    deallocate(address(0x1000));
    EXPECT_EQ(tracker_.predict_future_usage(1000.0), 0u);

    TrackerConfig config;
    config.enable_predictive_analysis = false;
    MemoryTracker::initialize(config);
    EXPECT_EQ(tracker_.predict_future_usage(1000.0), 10u);
}

TEST_F(Tracker, CountsTheAccessesOfTheAllocationThatHasTheAddress) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 32);
    allocate(&memory_[64], 32);

    tracker::track_access(&memory_[0], 4);
    tracker::track_access(&memory_[31], 1, true);
    tracker::track_access(&memory_[32], 4);  // Between the two
    tracker::track_access(&memory_[95], 1);
    tracker::track_access(&memory_[96], 4);
    tracker::track_access(nullptr, 4);

    const auto hot = tracker_.get_hot_allocations(1);
    ASSERT_EQ(hot.size(), 2u);
    EXPECT_EQ(hot[0].address, &memory_[0]);
    EXPECT_EQ(hot[0].access_count, 2u);
    EXPECT_EQ(hot[0].write_count, 1u);
    EXPECT_EQ(hot[0].accessed_bytes, 5u);
    EXPECT_GE(hot[0].last_access_time, hot[0].allocation_time);
    EXPECT_EQ(hot[1].access_count, 1u);
    EXPECT_TRUE(tracker_.get_hot_allocations(3).empty());
}

TEST_F(Tracker, StartsToFollowTheAccessesOfWhatWasAlreadyAlive) {
    allocate(&memory_[0], 32);
    tracker::track_access(&memory_[0], 4);
    EXPECT_TRUE(tracker_.get_hot_allocations(1).empty());

    TrackerConfig config;
    config.enable_access_tracking = true;
    MemoryTracker::initialize(config);
    tracker::track_access(&memory_[0], 4);

    EXPECT_EQ(tracker_.get_hot_allocations(1).size(), 1u);
}

TEST_F(Tracker, WhatIsUsedMostIsTheHottest) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    MemoryTracker::initialize(config);
    for (std::size_t i = 0; i < 3; ++i) allocate(&memory_[i * 32], 32);

    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 5; ++i) tracker::track_access(&memory_[32], 4);
    for (int i = 0; i < 100; ++i) tracker::track_access(&memory_[64], 4);
    const std::vector<HeatRegion> regions = tracker_.get_memory_heat_map();
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;

    // They cool down while the test runs, and the computer may take its time.
    const double what_stays = std::pow(0.95, elapsed.count()) - 1e-9;
    ASSERT_EQ(regions.size(), 2u);  // Nobody has used the first one.
    EXPECT_EQ(regions[0].address, &memory_[64]);
    EXPECT_LE(regions[0].temperature, 1.0);
    EXPECT_GE(regions[0].temperature, what_stays);
    EXPECT_EQ(regions[1].address, &memory_[32]);
    EXPECT_LE(regions[1].temperature, 0.5 + 1e-9);
    EXPECT_GE(regions[1].temperature, 0.5 * what_stays);
    EXPECT_EQ(tracker_.get_memory_heat_map(0.51).size(), 1u);

    config.enable_heat_mapping = false;
    MemoryTracker::initialize(config);
    EXPECT_TRUE(tracker_.get_memory_heat_map().empty());
    EXPECT_EQ(tracker_.get_hot_allocations(5).size(), 2u);
}

TEST_F(Tracker, FindsWhatHasNotBeenReleased) {
    allocate(&memory_[0], 100);
    tracker::track_alloc(&memory_[100], 100, 200, 8, AllocationCategory::Temporary, AllocatorType::Arena, "level", 7,
                         "enemies");
    allocate(&memory_[200], 8);
    tracker_.mark_as_intentional_leak(&memory_[200]);
    deallocate(&memory_[0]);

    const std::vector<LeakInfo> leaks = tracker_.detect_leaks(0.0);

    ASSERT_EQ(leaks.size(), 1u);
    EXPECT_EQ(leaks[0].allocation.address, &memory_[100]);
    EXPECT_EQ(leaks[0].allocation.actual_size, 200u);
    EXPECT_STREQ(leaks[0].allocation.tag, "enemies");
    EXPECT_GE(leaks[0].age, 0.0);
    EXPECT_TRUE(tracker_.detect_leaks(60.0).empty());

    TrackerConfig config;
    config.enable_leak_detection = false;
    MemoryTracker::initialize(config);
    EXPECT_TRUE(tracker_.detect_leaks(0.0).empty());
}

TEST_F(Tracker, SaysWhatIsStillAliveWhenItIsShutDown) {
    for (std::uint64_t i = 1; i <= 10; ++i) allocate(address(i * KB), KB);
    deallocate(address(10 * KB));
    const LoggedProblems problems;

    MemoryTracker::shutdown();

    EXPECT_TRUE(problems.mention("9 allocations are still alive"));
    EXPECT_TRUE(problems.mention("1024 bytes at 0x400 from test (body)"));
    EXPECT_EQ(problems.count(), 10u);
}

TEST_F(Tracker, DoesNothingAfterItIsShutDown) {
    allocate(&memory_[0], 32);
    deallocate(&memory_[0]);
    MemoryTracker::shutdown();

    std::thread user([this] {
        EXPECT_FALSE(tracker::is_enabled());
        allocate(&memory_[0], 32);
        tracker::track_access(&memory_[0], 4);
        deallocate(&memory_[0]);
        tracker_.enable_tracking();
        allocate(&memory_[0], 32);
        const ScopedAllocationTracker scope(&memory_[64], 8, 8, 8, AllocationCategory::Unknown, AllocatorType::Custom,
                                            "scope", 2);
        EXPECT_TRUE(tracker_.get_active_allocations().empty());
        EXPECT_TRUE(tracker_.get_allocation_timeline().empty());
        EXPECT_EQ(total().total_allocations, 0u);
    });
    user.join();
    MemoryTracker::shutdown();

    MemoryTracker::initialize();
    allocate(&memory_[0], 32);
    EXPECT_EQ(total().total_allocations, 1u);
}

TEST_F(Tracker, AScopeReleasesWhatItTracks) {
    const auto scope = [this](std::size_t position) {
        return ScopedAllocationTracker(&memory_[position], 8, 8, 8, AllocationCategory::Unknown, AllocatorType::Custom,
                                       "scope", 2);
    };
    {
        ScopedAllocationTracker first = scope(0);
        ScopedAllocationTracker second = scope(8);
        EXPECT_EQ(total().current_allocations, 2u);

        second = std::move(first);
        EXPECT_EQ(total().current_allocations, 1u);
        EXPECT_EQ(second.address(), &memory_[0]);
    }
    EXPECT_EQ(total().current_allocations, 0u);

    scope(0).release();
    EXPECT_EQ(total().current_allocations, 1u);
}

// Two places of the program that ask for memory.
[[gnu::noinline]] void load_textures(std::uint64_t count) {
    for (std::uint64_t i = 1; i <= count; ++i) allocate(address(0x100000 + i * 64), 1000);
}
[[gnu::noinline]] void load_sounds(std::uint64_t count) {
    for (std::uint64_t i = 1; i <= count; ++i) allocate(address(0x200000 + i * 64), 10);
}

TEST_F(Tracker, KnowsWhichPlacesOfTheProgramAskForMemory) {
#if !__has_include(<execinfo.h>)
    GTEST_SKIP() << "without backtrace()";
#endif
    TrackerConfig config;
    config.enable_call_stacks = true;
    config.call_stack_depth = 4;
    MemoryTracker::initialize(config);
    load_textures(3);
    load_sounds(5);
    for (std::uint64_t i = 1; i <= 5; ++i) deallocate(address(0x200000 + i * 64));

    const std::vector<AllocationHotspot> hotspots = tracker_.get_allocation_hotspots();

    ASSERT_EQ(hotspots.size(), 2u);
    EXPECT_EQ(hotspots[0].total_allocations, 3u);
    EXPECT_EQ(hotspots[0].total_bytes, 3000u);
    EXPECT_EQ(hotspots[1].total_allocations, 5u);
    EXPECT_EQ(hotspots[1].total_bytes, 50u);
    EXPECT_EQ(tracker_.get_active_allocations()[0].call_stack, hotspots[0].call_stack);
    EXPECT_EQ(tracker_.get_call_stack(hotspots[0].call_stack).size(), 4u);
    EXPECT_NE(tracker_.get_call_stack(hotspots[0].call_stack), tracker_.get_call_stack(hotspots[1].call_stack));
    for (const std::string& function : tracker_.get_call_stack(hotspots[0].call_stack)) {
        EXPECT_NE(function.find("+0x"), std::string::npos) << function;
    }
    EXPECT_TRUE(tracker_.get_call_stack(0).empty());

    tracker_.reset_all_stats();
    ASSERT_EQ(tracker_.get_allocation_hotspots().size(), 1u);
    EXPECT_EQ(tracker_.get_allocation_hotspots()[0].total_allocations, 3u);
    EXPECT_EQ(tracker_.get_allocation_hotspots()[0].total_bytes, 3000u);
    EXPECT_FALSE(tracker_.get_call_stack(hotspots[0].call_stack).empty());
}

std::vector<std::string> lines_of(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::vector<std::string> lines;
    for (std::string line; std::getline(file, line);) lines.push_back(line);
    return lines;
}

TEST_F(Tracker, WritesWhatItKnowsInFiles) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    MemoryTracker::initialize(config);
    allocate(address(0x1000), 30, 32);
    tracker::track_access(address(0x1000), 4);
    // With a name of its own, because another build can be running this test.
    const std::filesystem::path folder = testing::TempDir();
    const std::string file = (folder / ("ecscope_tracker_test_" + std::to_string(std::random_device{}()))).string();

    ASSERT_TRUE(tracker_.export_heat_map_data(file));
    std::vector<std::string> lines = lines_of(file);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0], "address,size,access_count,last_access_time,temperature,category");
    EXPECT_TRUE(lines[1].starts_with("0x1000,32,1,")) << lines[1];
    EXPECT_TRUE(lines[1].ends_with(",Physics_Bodies")) << lines[1];

    ASSERT_TRUE(tracker_.export_timeline_csv(file));
    lines = lines_of(file);
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_TRUE(lines[1].ends_with(",1,0,32,0,32")) << lines[1];

    // That all the text is right JSON is checked in check_tracking_example.cmake,
    // because CMake can read it.
    ASSERT_TRUE(tracker_.export_to_json(file));
    lines = lines_of(file);
    EXPECT_EQ(std::ranges::count_if(lines,
                                    [](const std::string& line) {
                                        return line.find(R"("name": "Physics_Bodies", "current_allocated": 32,)") !=
                                               std::string::npos;
                                    }),
              1);
    std::filesystem::remove(file);

    const LoggedProblems problems;
    EXPECT_FALSE(tracker_.export_to_json((folder / "missing" / "folder").string()));
    EXPECT_TRUE(problems.mention("could not write"));
}

TEST_F(Tracker, EveryNameFindsItsCategory) {
    for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(AllocationCategory::COUNT); ++i) {
        const auto category = static_cast<AllocationCategory>(i);
        EXPECT_EQ(category_from_string(category_name(category)), category);
    }
    EXPECT_EQ(category_from_string("nothing"), AllocationCategory::Unknown);
    EXPECT_EQ(category_from_string(nullptr), AllocationCategory::Unknown);
    EXPECT_STREQ(allocator_type_name(AllocatorType::Custom), "Custom");
    EXPECT_STREQ(allocator_type_name(static_cast<AllocatorType>(200)), "Invalid");

    allocate(&memory_[0], 8, 8, static_cast<AllocationCategory>(1000));
    EXPECT_EQ(tracker_.get_category_stats(AllocationCategory::Unknown).current_allocations, 1u);
}

TEST_F(Tracker, SeveralThreadsCanTrackAtOnce) {
    std::vector<std::thread> threads;
    for (std::uint64_t id = 1; id <= 2; ++id) {
        threads.emplace_back([id] {
            for (std::uint64_t i = 1; i <= 4000; ++i) allocate(address(id << 40 | i * 64), 16);
        });
    }
    for (std::thread& thread : threads) thread.join();

    EXPECT_EQ(total().current_allocations, 8000u);
    EXPECT_EQ(total().current_allocated, 8000u * 16u);
}

TEST_F(Tracker, SeveralThreadsCanUseTheSameMemory) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 64);
    std::vector<std::thread> threads;
    for (int id = 0; id < 2; ++id) {
        threads.emplace_back([this] {
            for (int i = 0; i < 2000; ++i) tracker::track_access(&memory_[0], 1);
        });
    }
    for (std::thread& thread : threads) thread.join();

    EXPECT_EQ(tracker_.get_hot_allocations()[0].access_count, 4000u);
}

// Eight threads allocate, use and release, while everything is asked for and
// the tracker is shut down and started again.
TEST_F(Tracker, SeveralThreadsCanDoEverything) {
    TrackerConfig config;
    config.enable_access_tracking = true;
    config.enable_call_stacks = true;
    config.enable_leak_detection = false;
    MemoryTracker::initialize(config);
    std::vector<std::thread> threads;
    std::atomic<int> working = 8;
    for (std::uint64_t id = 1; id <= 8; ++id) {
        threads.emplace_back([&working, id] {
            for (std::uint64_t i = 1; i <= 500; ++i) {
                void* own = address(id << 40 | i % 100 * 64);
                allocate(own, 16);
                tracker::track_access(own, 4, true);
                if (i % 3 != 0) deallocate(own);
            }
            --working;
        });
    }
    while (working > 0) {
        EXPECT_LE(tracker_.get_active_allocations().size(), 800u);
        tracker_.get_global_stats();
        tracker_.get_size_distribution();
        tracker_.get_allocation_timeline();
        tracker_.get_memory_heat_map();
        tracker_.get_hot_allocations(1);
        tracker_.get_freed_allocations();
        tracker_.detect_leaks(0.0);
        for (const AllocationHotspot& place : tracker_.get_allocation_hotspots()) {
            tracker_.get_call_stack(place.call_stack);
        }
        tracker_.predict_future_usage(1.0);
        tracker_.reset_all_stats();
        MemoryTracker::shutdown();
        MemoryTracker::initialize(config);
    }
    for (std::thread& thread : threads) thread.join();

    for (std::uint64_t id = 1; id <= 8; ++id) {
        for (std::uint64_t i = 0; i < 100; ++i) deallocate(address(id << 40 | i * 64));
    }
    EXPECT_EQ(total().current_allocations, 0u);
    EXPECT_EQ(total().current_allocated, 0u);
}

TEST_F(Tracker, EndsAtZeroWhenEverythingIsReleased) {
    std::vector<std::thread> threads;
    for (std::uint64_t id = 1; id <= 4; ++id) {
        threads.emplace_back([id] {
            for (std::uint64_t i = 1; i <= 1000; ++i) {
                allocate(address(id << 40 | i * 64), i);
                if (i % 2 == 0) deallocate(address(id << 40 | (i / 2) * 64));
            }
            for (std::uint64_t i = 501; i <= 1000; ++i) deallocate(address(id << 40 | i * 64));
        });
    }
    for (std::thread& thread : threads) thread.join();

    EXPECT_EQ(total().total_allocations, 4000u);
    EXPECT_EQ(total().current_allocations, 0u);
    EXPECT_EQ(total().current_allocated, 0u);
}

// What it costs to allocate, use and release when there are `alive` other
// allocations. The best of several tries is the one that other programs have
// disturbed least.
double seconds_per_allocation(std::uint64_t alive) {
    using Clock = std::chrono::steady_clock;
    TrackerConfig config;
    config.enable_access_tracking = true;
    config.enable_leak_detection = false;
    config.max_tracked_allocations = 200'000;
    MemoryTracker::initialize(config);
    std::vector<std::uint64_t> numbers(alive);
    for (std::uint64_t i = 0; i < alive; ++i) numbers[i] = i + 1;
    std::shuffle(numbers.begin(), numbers.end(), std::mt19937(20250917));
    for (const std::uint64_t number : numbers) allocate(address(number * 64), 16);

    constexpr std::uint64_t count = 1000;
    double best = std::numeric_limits<double>::max();
    for (int attempt = 0; attempt < 20; ++attempt) {
        const auto start = Clock::now();
        for (std::uint64_t i = 0; i < count; ++i) {
            void* const one = address((std::uint64_t{1} << 40) + i * 64);
            allocate(one, 16);
            tracker::track_access(address(numbers[i] * 64 + 8), 4);
            deallocate(one);
        }
        best = std::min(best, std::chrono::duration<double>(Clock::now() - start).count() / count);
    }
    MemoryTracker::shutdown();
    return best;
}

// Going through all the allocations would take a hundred times as long. The rest
// of the margin is for the caches of the processor and for whatever else the
// computer is doing.
TEST_F(Tracker, ItsCostDoesNotGrowWithWhatIsAlive) {
    const double few = seconds_per_allocation(1'600);
    const double many = seconds_per_allocation(160'000);

    EXPECT_LT(many, 10 * few) << "with 160,000 alive it costs " << many / few << " times as much as with 1,600";
}

}  // namespace
