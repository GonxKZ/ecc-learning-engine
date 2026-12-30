#pragma once

#include <ecscope/memory/arena.hpp>
#include <ecscope/memory/pool.hpp>

#include <cstddef>
#include <memory_resource>

// Lets the containers of std::pmr take their memory from an arena or a pool. The
// arena and the pool are borrowed: they have to live longer than the resource,
// and it does not reset them when it ends.
namespace ecscope::memory {

// Throws std::bad_alloc when the arena has no room. What a container gives back
// stays in the arena until its reset(), so a vector that grows leaves behind its
// previous blocks: it is worth calling reserve().
//
// Threads: for one at a time, like the arena.
class ArenaMemoryResource final : public std::pmr::memory_resource {
public:
    explicit ArenaMemoryResource(ArenaAllocator& arena) noexcept
        : arena_(arena) {}

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override;
    void do_deallocate(void* ptr, std::size_t bytes, std::size_t alignment) override;
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override;

    ArenaAllocator& arena_;
};

// Each request takes one block, so it suits the containers that ask for one node
// at a time: list, map, set. What does not fit in a block, such as the table of
// an unordered_map, is asked to another resource. By default there is none, and
// then that throws std::bad_alloc, the same as when the pool has no free block
// and cannot grow.
//
// Threads: for several, if the pool and the other resource are.
class PoolMemoryResource final : public std::pmr::memory_resource {
public:
    explicit PoolMemoryResource(
        PoolAllocator& pool, std::pmr::memory_resource* for_large_requests = std::pmr::null_memory_resource()) noexcept
        : pool_(pool)
        , for_large_requests_(for_large_requests) {}

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override;
    void do_deallocate(void* ptr, std::size_t bytes, std::size_t alignment) override;
    bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override;

    bool fits_in_a_block(std::size_t bytes, std::size_t alignment) const noexcept;

    PoolAllocator& pool_;
    std::pmr::memory_resource* for_large_requests_;
};

}  // namespace ecscope::memory
