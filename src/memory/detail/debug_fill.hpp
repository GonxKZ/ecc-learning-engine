#pragma once

namespace ecscope::memory::detail {

// Whether the allocators fill the memory with a pattern unless they are told
// otherwise. It depends on how the library is built, not on the program.
#ifdef NDEBUG
inline constexpr bool fill_by_default = false;
#else
inline constexpr bool fill_by_default = true;
#endif

}  // namespace ecscope::memory::detail
