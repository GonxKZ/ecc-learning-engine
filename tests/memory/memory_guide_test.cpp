// The code of docs/guides/MEMORY_MANAGEMENT.md. What is between two marks is in
// the guide as it is here, and the tests check what the guide says about it. The
// part of the guide about the tracker takes its code from
// examples/intermediate/memory-tracking.cpp.

#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/lockfree.hpp>
#include <ecscope/memory/pmr.hpp>
#include <ecscope/memory/pool.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using namespace ecscope::memory;
using ecscope::core::KB;
using lockfree::GenerationalPointer;
using lockfree::LockFreeQueue;

struct Position {
    float x, y;
};
struct DrawCommand {
    std::uint32_t texture;
    float x, y;
};
struct Bullet {
    float x, y, speed;
};

// [arena]
// One command for each object, in memory that lasts as long as the frame.
std::span<DrawCommand> make_commands(ArenaAllocator& frame, std::span<const Position> positions) {
    DrawCommand* const commands = arena_allocate<DrawCommand>(frame, positions.size());
    if (commands == nullptr) return {};  // There is no room
    for (std::size_t i = 0; i < positions.size(); ++i) {
        std::construct_at(&commands[i], DrawCommand{.texture = 1, .x = positions[i].x, .y = positions[i].y});
    }
    return {commands, positions.size()};
}
// [/arena]

TEST(MemoryGuide, TheMemoryOfAFrame) {
    const std::vector<Position> positions(500, Position{1, 2});
    std::vector<const DrawCommand*> places;
    const auto draw = [&places](std::span<const DrawCommand> commands) {
        ASSERT_EQ(commands.size(), 500u);
        EXPECT_EQ(commands.back().y, 2.0f);
        places.push_back(commands.data());
    };

    // [frames]
    ArenaAllocator frame(16 * KB, "frame");
    for (int i = 0; i < 3; ++i) {
        draw(make_commands(frame, positions));
        frame.reset();  // Everything that this frame has allocated, at once
    }
    // [/frames]

    EXPECT_EQ(places[1], places[0]);
    EXPECT_EQ(places[2], places[0]);
    EXPECT_EQ(frame.stats().peak_usage, 500 * sizeof(DrawCommand));
    EXPECT_TRUE(make_commands(frame, std::vector<Position>(5000)).empty());
}

// [scope]
float median(ArenaAllocator& arena, std::span<const float> values) {
    ScopedArena scratch(arena);  // When it ends, the arena goes back to this point
    float* const copy = scratch.allocate<float>(values.size());
    if (copy == nullptr) throw std::bad_alloc();
    const std::span<float> sorted(copy, values.size());
    std::uninitialized_copy(values.begin(), values.end(), copy);
    std::ranges::sort(sorted);
    return sorted[sorted.size() / 2];
}
// [/scope]

TEST(MemoryGuide, AScopeGivesBackOnlyWhatIsItsOwn) {
    ArenaAllocator arena(1024);
    int* const kept = arena_construct<int>(arena, 7);
    const std::size_t used = arena.used_size();

    EXPECT_EQ(median(arena, std::vector<float>{3, 1, 2}), 2.0f);
    EXPECT_EQ(arena.used_size(), used);
    EXPECT_GT(arena.stats().peak_usage, used);
    EXPECT_EQ(*kept, 7);
    EXPECT_THROW(median(arena, std::vector<float>(1000)), std::bad_alloc);
}

TEST(MemoryGuide, ObjectsThatComeAndGo) {
    // [pool]
    PoolAllocator pool = PoolAllocator::create_for_type<Bullet>(256, "bullets");
    Bullet* const bullet = pool.construct<Bullet>(10.0f, 20.0f, 300.0f);
    pool.destroy(bullet);

    // Or with a pointer that gives the block back on its own.
    const PoolPtr<Bullet> other = make_pooled<Bullet>(pool, 10.0f, 20.0f, 300.0f);
    // [/pool]

    EXPECT_EQ(other.get(), bullet);
    EXPECT_EQ(other->speed, 300.0f);
    EXPECT_EQ(pool.allocated_count(), 1u);
}

TEST(MemoryGuide, ContainersOnAnArena) {
    // [containers]
    ArenaAllocator level(64 * KB, "level");
    ArenaMemoryResource resource(level);
    std::pmr::vector<std::pmr::string> names(&resource);
    names.reserve(100);
    names.emplace_back("the door at the end of the corridor");
    // [/containers]

    EXPECT_TRUE(level.owns(names.data()));
    EXPECT_TRUE(level.owns(names.front().data()));
}

TEST(MemoryGuide, AVectorThatGrowsLeavesItsPreviousBlocks) {
    ArenaAllocator grows(64 * KB);
    ArenaMemoryResource on_grows(grows);
    std::pmr::vector<int> one_by_one(&on_grows);
    ArenaAllocator reserves(64 * KB);
    ArenaMemoryResource on_reserves(reserves);
    std::pmr::vector<int> reserved(&on_reserves);
    reserved.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        one_by_one.push_back(i);
        reserved.push_back(i);
    }

    EXPECT_EQ(reserves.used_size(), 1000 * sizeof(int));
    EXPECT_GT(grows.used_size(), reserves.used_size() * 3 / 2);
}

TEST(MemoryGuide, NodesOnAPool) {
    // [nodes]
    PoolAllocator pool(64, 1024, alignof(std::max_align_t), "nodes");
    PoolMemoryResource resource(pool, std::pmr::new_delete_resource());
    std::pmr::unordered_map<int, float> health(&resource);
    health[1] = 100.0f;
    // [/nodes]

    const std::size_t in_use = pool.allocated_count();
    EXPECT_GE(in_use, 1u);
    health.erase(1);
    EXPECT_EQ(pool.allocated_count(), in_use - 1);
}

TEST(MemoryGuide, OneThreadLoadsAndAnotherShows) {
    // [queue]
    LockFreeQueue<std::string> loaded;
    std::thread loader([&loaded] {
        for (int i = 0; i < 3; ++i) loaded.enqueue("level " + std::to_string(i));
    });

    std::vector<std::string> shown;
    while (shown.size() < 3) {
        if (std::optional<std::string> name = loaded.try_dequeue()) {
            shown.push_back(std::move(*name));
        } else {
            std::this_thread::yield();  // There is nothing yet. A game would draw a frame
        }
    }
    loader.join();
    // [/queue]

    EXPECT_EQ(shown, (std::vector<std::string>{"level 0", "level 1", "level 2"}));
}

TEST(MemoryGuide, AListThatChangesAndComesBack) {
    // [aba]
    struct Node {
        Node* next;
    };
    Node c{nullptr}, b{&c}, a{&b};
    std::atomic<Node*> head = &a;  // a -> b -> c

    // A thread is going to take out the first one. It looks at who comes next...
    Node* first = head.load();
    Node* const next = first->next;

    // ...and stops here. Another one takes out a and b, and gives a back.
    a.next = &c;
    head = &a;  // a -> c, and b is in use

    // The first thread goes on. The head is still a, so for it nothing changed.
    const bool changed = head.compare_exchange_strong(first, next);
    // [/aba]

    EXPECT_TRUE(changed);
    EXPECT_EQ(head.load(), &b);

    // [generation]
    GenerationalPointer<Node> safe_head(&a, 0);
    auto [seen, generation] = safe_head.load();
    safe_head.store(&a, 2);  // Two changes later, a is again the first one
    const bool changed_too = safe_head.compare_exchange_strong(seen, generation, next, 1);
    // [/generation]

    EXPECT_FALSE(changed_too);
    EXPECT_EQ(safe_head.load().first, &a);
}

}  // namespace
