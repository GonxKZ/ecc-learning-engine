#pragma once

#include <ecscope/core/types.hpp>

#include <cstddef>
#include <limits>
#include <memory>
#include <new>

namespace ecscope::memory {

// What an allocator remembers of an allocation that is alive. The texts are
// those that the caller gave, without a copy.
struct AllocationInfo {
    void* ptr;
    usize size;
    usize alignment;
    const char* category;
    f64 timestamp;  // In seconds, from core::get_time_seconds()

    // Where it was asked for, or null and zero if nobody said it.
    const char* file;
    int line;
    const char* function;
};

// What the allocators share. It can change at any time.
namespace detail {

struct AlignedDelete {
    std::align_val_t alignment{alignof(std::max_align_t)};

    void operator()(byte* memory) const noexcept { ::operator delete(memory, alignment); }
};
using AlignedMemory = std::unique_ptr<byte[], AlignedDelete>;

// Throws std::bad_alloc if there is not so much memory. The sizes that no
// object can have are not even asked for, because with AddressSanitizer that
// ends the program.
inline AlignedMemory allocate_aligned(usize size, usize alignment) {
    if (size > static_cast<usize>(std::numeric_limits<isize>::max())) throw std::bad_alloc();
    const std::align_val_t aligned{alignment};
    return AlignedMemory(static_cast<byte*>(::operator new(size, aligned)), AlignedDelete{aligned});
}

// The bytes of `count` elements. If they are more than a usize can say, the
// largest one, which no allocator has.
constexpr usize array_bytes(usize count, usize element_size) noexcept {
    constexpr usize largest = std::numeric_limits<usize>::max();
    return count > largest / element_size ? largest : count * element_size;
}

template <typename T>
constexpr usize array_bytes(usize count) noexcept {
    return array_bytes(count, sizeof(T));
}

}  // namespace detail

}  // namespace ecscope::memory
