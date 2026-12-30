// What the comments say of a logger that uses the pool, and of an allocation
// inside another one.
#include <ecscope/core/log.hpp>
#include <ecscope/memory/memory_tracker.hpp>
#include <ecscope/memory/pool.hpp>

#include <cstddef>
#include <iostream>
#include <memory>
#include <string_view>

using namespace ecscope;
using namespace ecscope::memory;

class Asks final : public core::Logger {
public:
    void log(core::LogLevel, std::string_view, std::string_view, int, std::string_view) override {
        std::cout << "the logger asks for the report" << std::endl;
        std::cout << "it has " << pool_registry::generate_system_report().size() << " characters" << std::endl;
    }
    void set_level(core::LogLevel) override {}
    core::LogLevel level() const override { return core::LogLevel::Warn; }
    void flush() override {}
};

int main(int argc, char** argv) {
    const std::string_view what = argc > 1 ? argv[1] : "";
    if (what == "logger") {
        PoolAllocator pool(32, 1, 16, "test");
        core::set_logger(std::make_unique<Asks>());
        int other = 0;
        pool.deallocate(&other);
        std::cout << "it ended" << std::endl;
    }
    if (what == "inside") {
        TrackerConfig config;
        config.enable_access_tracking = true;
        MemoryTracker::initialize(config);
        std::byte memory[128];
        tracker::track_alloc(memory, 128, 128, 1, AllocationCategory::Unknown, AllocatorType::Custom, "outer", 0);
        tracker::track_alloc(memory + 32, 32, 32, 1, AllocationCategory::Unknown, AllocatorType::Custom, "inner", 0);
        tracker::track_access(memory + 40, 1);
        tracker::track_access(memory + 100, 1);
        for (const auto& one : MemoryTracker::instance().get_active_allocations()) {
            std::cout << one.allocator_name << ": " << one.access_count << " accesses" << std::endl;
        }
    }
}
