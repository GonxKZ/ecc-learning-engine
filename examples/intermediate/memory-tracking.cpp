// What a program can find out about its own memory. A small game loads a level
// and plays some frames, and has a mistake: it forgets some of its bullets. It
// tells the tracker about each allocation, and asks it what is alive, what is
// used most, what was forgotten and when everything happened.
//
//   ecscope_example_memory-tracking [folder]
//
// writes in that folder, or in the current one, memory.json,
// memory_timeline.csv and memory_heat_map.csv.

#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/memory_tracker.hpp>
#include <ecscope/memory/pool.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <format>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace ecscope::memory;

template <typename... Args>
void print(std::format_string<Args...> format, Args&&... args) {
    std::cout << std::format(format, std::forward<Args>(args)...) << '\n';
}

struct Transform {
    float x, y, z, angle;
};
struct Velocity {
    float x, y, z;
};
struct DrawCommand {
    std::uint32_t texture;
    float x, y;
};
struct Bullet {
    float x, y, speed_x, speed_y, seconds_left;
};

// [tracked-pool]
// The allocators do not call the tracker: the program tells it what it wants to
// see. This pool tells it everything.
template <typename T>
class TrackedPool {
public:
    TrackedPool(const std::string& name, AllocationCategory category)
        : pool_(PoolAllocator::create_for_type<T>(256, name))
        , category_(category) {}

    T* create() {
        T* const object = pool_.construct<T>();
        tracker::track_alloc(object, sizeof(T), pool_.block_size(), pool_.alignment(), category_, AllocatorType::Pool,
                             pool_.name().c_str(), 0);
        return object;
    }

    void destroy(T* object) {
        // First the tracker: once the pool has the block, another thread can get
        // it and say so.
        tracker::track_dealloc(object, AllocatorType::Pool, pool_.name().c_str(), 0);
        pool_.destroy(object);
    }

private:
    PoolAllocator pool_;
    AllocationCategory category_;
};
// [/tracked-pool]

// The same with an arena, which releases everything at once.
class TrackedArena {
public:
    TrackedArena(std::size_t size, const std::string& name)
        : arena_(size, name) {}
    ~TrackedArena() { reset(); }

    TrackedArena(const TrackedArena&) = delete;
    TrackedArena& operator=(const TrackedArena&) = delete;

    template <typename T>
    std::span<T> allocate(std::size_t count, AllocationCategory category, const char* tag) {
        const std::size_t before = arena_.used_size();
        T* const start = arena_allocate<T>(arena_, count);
        if (start == nullptr) throw std::bad_alloc();
        std::uninitialized_value_construct_n(start, count);

        // An allocation takes the gap that its alignment leaves before it.
        const std::size_t taken = arena_.used_size() - before;
        tracker::track_alloc(start, count * sizeof(T), taken, alignof(T), category, AllocatorType::Arena,
                             arena_.name().c_str(), 0, tag);
        allocations_.push_back(start);
        return {start, count};
    }

    void reset() {
        for (void* const start : allocations_) {
            tracker::track_dealloc(start, AllocatorType::Arena, arena_.name().c_str(), 0);
        }
        allocations_.clear();
        arena_.reset();
    }

private:
    ArenaAllocator arena_;
    std::vector<void*> allocations_;
};

// [what-is-alive]
void describe_what_is_alive() {
    const MemoryTracker& tracker = MemoryTracker::instance();
    const CategoryStats total = tracker.get_global_stats().total;
    print("{} allocations are alive and take {} bytes, {} of them of padding:", total.current_allocations,
          total.current_allocated, total.alignment_waste);
    for (const CategoryStats& stats : tracker.get_all_category_stats()) {
        print("  {:<18} {:>4} {:>9} bytes, at most {} at once", category_name(stats.category),
              stats.current_allocations, stats.current_allocated, stats.peak_allocated);
    }
}
// [/what-is-alive]

void describe_the_sizes() {
    print("\nHow many there are of each size:");
    for (const SizeDistribution::Bucket& bucket : MemoryTracker::instance().get_size_distribution().buckets) {
        if (bucket.allocation_count == 0) continue;
        print("  from {} to {} bytes: {}, which is {:.0f} %", bucket.min_size, bucket.max_size, bucket.allocation_count,
              bucket.percentage);
    }
}

void describe_what_is_used() {
    print("\nWhat is used, from the most used:");
    for (const TrackerAllocationInfo& info : MemoryTracker::instance().get_hot_allocations(1)) {
        print("  {:<10} {:>2} times, {} of them to write", info.tag, info.access_count, info.write_count);
    }
}

// [frame]
// One call for each array that is used, and not for each element.
void move(std::span<Transform> transforms, std::span<const Velocity> velocities, float seconds) {
    tracker::track_access(transforms.data(), transforms.size_bytes(), true);
    tracker::track_access(velocities.data(), velocities.size_bytes());
    for (std::size_t i = 0; i < velocities.size(); ++i) {
        transforms[i].x += velocities[i].x * seconds;
        transforms[i].y += velocities[i].y * seconds;
        transforms[i].z += velocities[i].z * seconds;
    }
}
// [/frame]

void draw(std::span<const Transform> transforms, std::span<const std::byte> texture, TrackedArena& frame) {
    const std::span<DrawCommand> commands =
        frame.allocate<DrawCommand>(transforms.size(), AllocationCategory::Renderer_Meshes, "commands");
    tracker::track_access(transforms.data(), transforms.size_bytes());
    tracker::track_access(texture.data(), texture.size_bytes());
    tracker::track_access(commands.data(), commands.size_bytes(), true);
    for (std::size_t i = 0; i < commands.size(); ++i) commands[i] = {1, transforms[i].x, transforms[i].y};
}

void shoot(TrackedPool<Bullet>& bullets) {
    for (int i = 0; i < 10; ++i) {
        Bullet* const bullet = bullets.create();
        const bool hits_a_wall = i % 5 != 0;
        // The mistake: nobody destroys the ones that leave the screen.
        if (hits_a_wall) bullets.destroy(bullet);
    }
}

void play(TrackedPool<Bullet>& bullets, const std::filesystem::path& folder) {
    TrackedArena level(2'000'000, "level");
    const auto transforms = level.allocate<Transform>(1000, AllocationCategory::ECS_Components, "transforms");
    const auto velocities = level.allocate<Velocity>(333, AllocationCategory::ECS_Components, "velocities");
    constexpr std::size_t pixels = std::size_t{512} * 512;
    const auto texture = level.allocate<std::byte>(pixels * 4, AllocationCategory::Renderer_Textures, "texture");
    level.allocate<std::int16_t>(44'100, AllocationCategory::Audio_Buffers, "music");

    TrackedArena frame(100'000, "frame");
    for (int i = 0; i < 5; ++i) {
        move(transforms, velocities, 0.05f);
        shoot(bullets);
        draw(transforms, texture, frame);
        frame.reset();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));  // The rest of the frame
    }

    describe_what_is_alive();
    describe_the_sizes();
    describe_what_is_used();

    // [files]
    const MemoryTracker& tracker = MemoryTracker::instance();
    if (!tracker.export_to_json((folder / "memory.json").string()) ||
        !tracker.export_timeline_csv((folder / "memory_timeline.csv").string()) ||
        !tracker.export_heat_map_data((folder / "memory_heat_map.csv").string())) {
        throw std::runtime_error("the files could not be written in " + folder.string());
    }
    // [/files]
}

// [leaks]
// When nothing should be alive, everything that is alive has been forgotten.
void find_leaks() {
    const std::vector<LeakInfo> leaks = MemoryTracker::instance().detect_leaks(0.0);
    print("\nThe level is over and {} allocations are still alive:", leaks.size());
    for (const LeakInfo& leak : leaks) {
        print("  {} bytes of {}, from {:.1f} seconds ago", leak.allocation.size, leak.allocation.allocator_name,
              leak.age);
    }
}
// [/leaks]

void describe_the_timeline() {
    print("\nEach tenth of a second in which something changed:");
    const std::vector<TimeSlot> timeline = MemoryTracker::instance().get_allocation_timeline();
    for (const TimeSlot& slot : timeline) {
        print("  {:.1f} s: {} allocated, {} released, at most {} bytes at once",
              slot.start_time - timeline.front().start_time, slot.allocations, slot.deallocations, slot.peak_usage);
    }
}

// The best of several times is the one with fewer interruptions.
double seconds_of_many_bullets(TrackedPool<Bullet>& bullets) {
    using Clock = std::chrono::steady_clock;
    double best = std::numeric_limits<double>::max();
    for (int attempt = 0; attempt < 20; ++attempt) {
        const auto start = Clock::now();
        for (int i = 0; i < 1000; ++i) bullets.destroy(bullets.create());
        best = std::min(best, std::chrono::duration<double>(Clock::now() - start).count());
    }
    return best;
}

void compare_the_time(TrackedPool<Bullet>& bullets) {
    const double with_tracker = seconds_of_many_bullets(bullets);
    MemoryTracker::instance().disable_tracking();
    const double without_tracker = seconds_of_many_bullets(bullets);
    MemoryTracker::instance().enable_tracking();
    print("\nWith the tracker, creating and destroying a bullet takes {:.1f} times as long.",
          with_tracker / without_tracker);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        // [start]
        TrackerConfig config;
        config.enable_access_tracking = true;
        MemoryTracker::initialize(config);
        // [/start]

        TrackedPool<Bullet> bullets("bullets", AllocationCategory::Physics_Bodies);
        play(bullets, argc > 1 ? argv[1] : ".");
        find_leaks();
        describe_the_timeline();
        compare_the_time(bullets);

        // Writes in the log what is still alive.
        MemoryTracker::shutdown();
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
