#include <ecscope/core/id.hpp>

namespace ecscope::core {

// Initialize static members
std::atomic<u32> ComponentID::next_id_{0};
std::atomic<u32> ArchetypeID::next_id_{0};

}  // namespace ecscope::core
