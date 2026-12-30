#include <ecscope/memory/pmr.hpp>

#include <algorithm>
#include <new>

namespace ecscope::memory {

void* ArenaMemoryResource::do_allocate(std::size_t bytes, std::size_t alignment) {
    // An arena gives nothing for zero bytes, and here that would mean that there
    // is no room.
    void* const block = arena_.try_allocate(std::max<std::size_t>(bytes, 1), alignment);
    if (!block) throw std::bad_alloc();
    return block;
}

void ArenaMemoryResource::do_deallocate(void*, std::size_t, std::size_t) {}

bool ArenaMemoryResource::do_is_equal(const std::pmr::memory_resource& other) const noexcept {
    const auto* const same_type = dynamic_cast<const ArenaMemoryResource*>(&other);
    return same_type && &same_type->arena_ == &arena_;
}

bool PoolMemoryResource::fits_in_a_block(std::size_t bytes, std::size_t alignment) const noexcept {
    return bytes <= pool_.block_size() && alignment <= pool_.alignment();
}

void* PoolMemoryResource::do_allocate(std::size_t bytes, std::size_t alignment) {
    if (!fits_in_a_block(bytes, alignment)) return for_large_requests_->allocate(bytes, alignment);
    void* const block = pool_.allocate();
    if (!block) throw std::bad_alloc();
    return block;
}

void PoolMemoryResource::do_deallocate(void* ptr, std::size_t bytes, std::size_t alignment) {
    if (fits_in_a_block(bytes, alignment)) {
        pool_.deallocate(ptr);
    } else {
        for_large_requests_->deallocate(ptr, bytes, alignment);
    }
}

bool PoolMemoryResource::do_is_equal(const std::pmr::memory_resource& other) const noexcept {
    const auto* const same_type = dynamic_cast<const PoolMemoryResource*>(&other);
    return same_type && &same_type->pool_ == &pool_ && same_type->for_large_requests_->is_equal(*for_large_requests_);
}

}  // namespace ecscope::memory
