#include <ecscope/memory/memory_tracker.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>

namespace {

using namespace ecscope::memory;

// The tracker is one for the whole program, so each test looks at what changes.
class Tracker : public testing::Test {
protected:
    Tracker() { MemoryTracker::initialize(TrackerConfig()); }
    ~Tracker() override { MemoryTracker::initialize(TrackerConfig()); }

    static CategoryStats bodies() {
        return MemoryTracker::instance().get_category_stats(AllocationCategory::Physics_Bodies);
    }
    static void allocate(void* address, std::size_t size, std::size_t actual_size) {
        tracker::track_alloc(address, size, actual_size, 8, AllocationCategory::Physics_Bodies,
                             AllocatorType::Pool, "test", 1, "body");
    }
    static void deallocate(void* address) {
        tracker::track_dealloc(address, AllocatorType::Pool, "test", 1);
    }

    std::byte memory_[256];
};

TEST_F(Tracker, CountsTheMemoryOfEachCategory) {
    const CategoryStats before = bodies();

    allocate(&memory_[0], 30, 32);
    allocate(&memory_[32], 60, 64);
    EXPECT_EQ(bodies().current_allocations - before.current_allocations, 2u);
    EXPECT_EQ(bodies().current_allocated - before.current_allocated, 96u);

    deallocate(&memory_[0]);
    EXPECT_EQ(bodies().current_allocations - before.current_allocations, 1u);
    EXPECT_EQ(bodies().current_allocated - before.current_allocated, 64u);

    deallocate(&memory_[32]);
    EXPECT_EQ(bodies().current_allocated, before.current_allocated);
    EXPECT_EQ(bodies().total_allocations - before.total_allocations, 2u);
}

TEST_F(Tracker, DescribesWhatIsAllocatedNow) {
    allocate(&memory_[0], 30, 32);

    const auto active = MemoryTracker::instance().get_active_allocations();
    const auto found = std::find_if(active.begin(), active.end(),
                                    [this](const auto& info) { return info.address == &memory_[0]; });
    ASSERT_NE(found, active.end());
    EXPECT_EQ(found->size, 30u);
    EXPECT_EQ(found->category, AllocationCategory::Physics_Bodies);
    EXPECT_STREQ(found->allocator_name, "test");
    EXPECT_STREQ(found->tag, "body");

    deallocate(&memory_[0]);
    for (const auto& info : MemoryTracker::instance().get_active_allocations()) {
        EXPECT_NE(info.address, &memory_[0]);
    }
}

TEST_F(Tracker, IgnoresWhatTheConfigurationLeavesOut) {
    const CategoryStats before = bodies();

    TrackerConfig config;
    config.min_tracked_size = 16;
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 8, 8);
    EXPECT_EQ(bodies().total_allocations, before.total_allocations);

    config = TrackerConfig();
    config.ignored_categories.insert(AllocationCategory::Physics_Bodies);
    MemoryTracker::initialize(config);
    allocate(&memory_[0], 32, 32);
    EXPECT_EQ(bodies().total_allocations, before.total_allocations);

    config = TrackerConfig();
    config.enable_tracking = false;
    MemoryTracker::initialize(config);
    EXPECT_FALSE(tracker::is_enabled());
    allocate(&memory_[0], 32, 32);
    EXPECT_EQ(bodies().total_allocations, before.total_allocations);
}

}  // namespace
