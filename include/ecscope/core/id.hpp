#pragma once

#include <ecscope/core/types.hpp>
#include <atomic>
#include <format>
#include <functional>
#include <ostream>
#include <string>

namespace ecscope::core {

// Entity ID with generational index for detecting dangling references
struct EntityID {
    u32 index;      // Index into entity array
    u32 generation; // Generation counter to detect stale references
    
    constexpr EntityID() noexcept : index(INVALID_ID), generation(0) {}
    constexpr EntityID(u32 idx, u32 gen) noexcept : index(idx), generation(gen) {}
    
    // Validity check
    constexpr bool is_valid() const noexcept {
        return index != INVALID_ID;
    }

    // Get combined value for string conversion
    constexpr u32 value() const noexcept {
        return index;
    }

    // Static invalid instance
    static constexpr EntityID invalid() noexcept {
        return EntityID{};
    }
    
    // Comparison operators
    constexpr bool operator==(const EntityID& other) const noexcept {
        return index == other.index && generation == other.generation;
    }
    
    constexpr bool operator!=(const EntityID& other) const noexcept {
        return !(*this == other);
    }
    
    constexpr bool operator<(const EntityID& other) const noexcept {
        if (index != other.index) return index < other.index;
        return generation < other.generation;
    }
    
    // For use in hash containers
    struct Hash {
        constexpr usize operator()(const EntityID& id) const noexcept {
            // Combine index and generation using FNV-1a style hash
            usize hash = 2166136261u;
            hash ^= id.index;
            hash *= 16777619u;
            hash ^= id.generation;
            hash *= 16777619u;
            return hash;
        }
    };
    
    // String representation for debugging
    constexpr u64 as_u64() const noexcept {
        return (static_cast<u64>(generation) << 32) | index;
    }
    
    static constexpr EntityID from_u64(u64 value) noexcept {
        return EntityID(
            static_cast<u32>(value & 0xFFFFFFFF),
            static_cast<u32>(value >> 32)
        );
    }
};

// Invalid/null entity constant
constexpr EntityID NULL_ENTITY{};

// Component type ID - unique identifier for each component type
class ComponentID {
private:
    static std::atomic<u32> next_id_;
    u32 id_;
    
public:
    explicit constexpr ComponentID(u32 id) noexcept : id_(id) {}
    
    constexpr u32 value() const noexcept { return id_; }

    // Validity check
    constexpr bool is_valid() const noexcept {
        return id_ != INVALID_ID;
    }

    // Static invalid instance
    static constexpr ComponentID invalid() noexcept {
        return ComponentID(INVALID_ID);
    }

    constexpr bool operator==(const ComponentID& other) const noexcept {
        return id_ == other.id_;
    }
    
    constexpr bool operator!=(const ComponentID& other) const noexcept {
        return id_ != other.id_;
    }
    
    constexpr bool operator<(const ComponentID& other) const noexcept {
        return id_ < other.id_;
    }
    
    // Generate next unique component ID (thread-safe)
    static ComponentID next() noexcept {
        return ComponentID(next_id_.fetch_add(1, std::memory_order_relaxed));
    }
    
    // For use in hash containers
    struct Hash {
        constexpr usize operator()(const ComponentID& id) const noexcept {
            return static_cast<usize>(id.value());
        }
    };
};

// Type-safe component ID generator
template<typename T>
ComponentID component_id() noexcept {
    static const ComponentID id = ComponentID::next();
    return id;
}

// Entity generation manager - thread-safe entity ID generator
class EntityIDGenerator {
private:
    std::atomic<u32> next_index_{0};
    
public:
    // Generate new entity ID
    EntityID create() noexcept {
        u32 index = next_index_.fetch_add(1, std::memory_order_relaxed);
        return EntityID(index, 1); // Start with generation 1 (0 reserved for null)
    }
    
    // Create new generation for recycled index (for entity recycling)
    EntityID recycle(u32 index, u32 old_generation) noexcept {
        u32 new_generation = old_generation + 1;
        // Handle overflow (though unlikely in practice)
        if (new_generation == 0) {
            new_generation = 1;
        }
        return EntityID(index, new_generation);
    }
    
    // Reset generator (mainly for testing)
    void reset() noexcept {
        next_index_.store(0, std::memory_order_relaxed);
    }
};

// Archetype ID - unique identifier for each archetype
class ArchetypeID {
private:
    static std::atomic<u32> next_id_;
    u32 id_;

public:
    constexpr ArchetypeID() noexcept : id_(INVALID_ID) {}
    explicit constexpr ArchetypeID(u32 id) noexcept : id_(id) {}

    constexpr u32 value() const noexcept { return id_; }

    // Validity check
    constexpr bool is_valid() const noexcept {
        return id_ != INVALID_ID;
    }

    // Static invalid instance
    static constexpr ArchetypeID invalid() noexcept {
        return ArchetypeID(INVALID_ID);
    }

    constexpr bool operator==(const ArchetypeID& other) const noexcept {
        return id_ == other.id_;
    }

    constexpr bool operator!=(const ArchetypeID& other) const noexcept {
        return id_ != other.id_;
    }

    constexpr bool operator<(const ArchetypeID& other) const noexcept {
        return id_ < other.id_;
    }

    // Generate next unique archetype ID (thread-safe)
    static ArchetypeID next() noexcept {
        return ArchetypeID(next_id_.fetch_add(1, std::memory_order_relaxed));
    }

    // For use in hash containers
    struct Hash {
        constexpr usize operator()(const ArchetypeID& id) const noexcept {
            return static_cast<usize>(id.value());
        }
    };
};

// Global entity ID generator
inline EntityIDGenerator& entity_id_generator() noexcept {
    static EntityIDGenerator generator;
    return generator;
}

// The text of each ID, for messages. An entity shows its index and its
// generation, because two entities can share the index.
inline std::string to_string(const EntityID& id) {
    return std::format("EntityID({}:{})", id.index, id.generation);
}

inline std::string to_string(const ComponentID& id) {
    return std::format("ComponentID({})", id.value());
}

inline std::string to_string(const ArchetypeID& id) {
    return std::format("ArchetypeID({})", id.value());
}

inline std::ostream& operator<<(std::ostream& os, const EntityID& id) { return os << to_string(id); }
inline std::ostream& operator<<(std::ostream& os, const ComponentID& id) { return os << to_string(id); }
inline std::ostream& operator<<(std::ostream& os, const ArchetypeID& id) { return os << to_string(id); }

namespace detail {
    // Formats an ID as its text, so it takes the same width and alignment.
    template<typename ID>
    struct IDFormatter : std::formatter<std::string> {
        template<typename Context>
        auto format(const ID& id, Context& context) const {
            return std::formatter<std::string>::format(to_string(id), context);
        }
    };
}

} // namespace ecscope::core

template<>
struct std::formatter<ecscope::core::EntityID>
    : ecscope::core::detail::IDFormatter<ecscope::core::EntityID> {};

template<>
struct std::formatter<ecscope::core::ComponentID>
    : ecscope::core::detail::IDFormatter<ecscope::core::ComponentID> {};

template<>
struct std::formatter<ecscope::core::ArchetypeID>
    : ecscope::core::detail::IDFormatter<ecscope::core::ArchetypeID> {};

// Hash specialization for EntityID in std namespace
namespace std {
    template<>
    struct hash<ecscope::core::EntityID> {
        usize operator()(const ecscope::core::EntityID& id) const noexcept {
            return ecscope::core::EntityID::Hash{}(id);
        }
    };
    
    template<>
    struct hash<ecscope::core::ComponentID> {
        usize operator()(const ecscope::core::ComponentID& id) const noexcept {
            return ecscope::core::ComponentID::Hash{}(id);
        }
    };

    template<>
    struct hash<ecscope::core::ArchetypeID> {
        usize operator()(const ecscope::core::ArchetypeID& id) const noexcept {
            return ecscope::core::ArchetypeID::Hash{}(id);
        }
    };
}
