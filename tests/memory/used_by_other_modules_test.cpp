// The part of this module that ecs and physics use, called as they do it. If a
// name or its arguments change, it is noticed here, and not when one of them
// stops compiling.

#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/memory_tracker.hpp>
#include <ecscope/memory/pool.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <string>

namespace {

using ecscope::core::MB;
namespace memory = ecscope::memory;

struct Contact {
    float values[5];
};

TEST(UsedByOtherModules, TheArena) {
    const std::string name = "world";
    const auto arena = std::make_unique<memory::ArenaAllocator>(1 * MB, name + "_Arena", true);
    ASSERT_NE(memory::arena_allocate<Contact>(*arena, 10, name.c_str()), nullptr);
    EXPECT_EQ(arena->total_size(), 1 * MB);
    EXPECT_EQ(arena->used_size(), 10 * sizeof(Contact));

    arena->reset();
    EXPECT_EQ(arena->used_size(), 0u);
    EXPECT_EQ(arena->stats().allocation_count, 1u);
    arena->clear();
    EXPECT_EQ(arena->stats().allocation_count, 0u);
}

TEST(UsedByOtherModules, ThePool) {
    const std::string name = "world";
    const auto pool =
        std::make_unique<memory::PoolAllocator>(sizeof(Contact), 100, alignof(Contact), name + "_Contacts", true);
    ASSERT_NE(pool->allocate(), nullptr);
    EXPECT_EQ(pool->total_capacity(), 100u);
    EXPECT_EQ(pool->allocated_count(), 1u);
    EXPECT_GE(pool->block_size(), sizeof(Contact));

    pool->reset();
    EXPECT_EQ(pool->allocated_count(), 0u);
    EXPECT_EQ(pool->shrink_pool(), 0u);
}

TEST(UsedByOtherModules, TheTracker) {
    using memory::AllocationCategory;
    using memory::AllocatorType;
    memory::TrackerConfig config;
    config.enable_tracking = true;
    config.enable_call_stacks = false;
    config.enable_access_tracking = true;
    config.enable_heat_mapping = true;
    config.enable_leak_detection = true;
    config.enable_predictive_analysis = true;
    memory::MemoryTracker::initialize(config);
    const memory::MemoryTracker& tracker = memory::MemoryTracker::instance();

    Contact contact{};
    for (const AllocationCategory category : {AllocationCategory::ECS_Components, AllocationCategory::Physics_Bodies,
                                              AllocationCategory::Physics_Collision, AllocationCategory::Debug_Tools}) {
        memory::tracker::track_alloc(&contact, sizeof(Contact), sizeof(Contact), alignof(Contact), category,
                                     AllocatorType::Pool, "contacts", 1);
        memory::tracker::track_access(&contact, sizeof(Contact), true);
        EXPECT_EQ(tracker.get_category_stats(category).current_allocated, sizeof(Contact));
        EXPECT_EQ(tracker.get_hot_allocations(1).size(), 1u);

        memory::tracker::track_dealloc(&contact, AllocatorType::Pool, "contacts", 1);
        EXPECT_EQ(tracker.get_category_stats(category).current_allocated, 0u);
    }

    memory::MemoryTracker::shutdown();
    memory::MemoryTracker::initialize();
}

}  // namespace
