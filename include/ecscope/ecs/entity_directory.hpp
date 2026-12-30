#pragma once

#include <ecscope/core/types.hpp>
#include <ecscope/ecs/entity.hpp>

#include <algorithm>
#include <limits>
#include <memory_resource>
#include <stdexcept>
#include <vector>

namespace ecscope::ecs {

// Gives out the entity IDs of a registry and knows where each entity is.
//
// The index of an ID is a position in this list, so an entity is found with one
// read, however many there are. When an entity is destroyed, the next one that
// is created takes its index with the following generation. An ID kept from
// before has the old one, and that is how it is known not to be valid.
class EntityDirectory {
public:
    // The archetype that has the entity and its row in it.
    struct Location {
        u32 archetype;
        u32 row;
    };

private:
    static constexpr u32 none = std::numeric_limits<u32>::max();

    // A free index has no archetype. Its row is the next free index, so the
    // list of the free ones takes no memory and destroying cannot fail.
    struct Slot {
        u32 generation;
        Location location;
    };

    std::pmr::vector<Slot> slots_;
    u32 first_generation_;
    u32 first_free_ = none;
    usize size_ = 0;

public:
    // The first generation only matters to test what happens after the last one.
    explicit EntityDirectory(std::pmr::memory_resource* memory = std::pmr::get_default_resource(),
                             u32 first_generation = 1)
        : slots_(memory)
        , first_generation_(first_generation) {}

    // Makes room for one more entity. create() needs it and, after it, cannot fail.
    void reserve_one() {
        if (first_free_ != none) return;
        if (slots_.size() == none) throw std::length_error("A registry cannot have more entities");
        if (slots_.size() == slots_.capacity()) slots_.reserve(std::max<usize>(16, slots_.size() * 2));
    }

    Entity create(Location location) noexcept {
        u32 index = first_free_;
        if (index == none) {
            index = static_cast<u32>(slots_.size());
            slots_.push_back({first_generation_, location});
        } else {
            first_free_ = slots_[index].location.row;
            slots_[index].location = location;
        }
        ++size_;
        return Entity(index, slots_[index].generation);
    }

    // The entity has to exist, here and in move().
    void destroy(Entity entity) noexcept {
        Slot& slot = slots_[entity.index];
        slot.location = {none, none};
        --size_;
        // After the last generation the index is not used again. Starting over
        // would make valid the ID of an entity destroyed long ago.
        if (slot.generation == std::numeric_limits<u32>::max()) return;
        ++slot.generation;
        slot.location.row = first_free_;
        first_free_ = entity.index;
    }

    void move(Entity entity, Location location) noexcept { slots_[entity.index].location = location; }

    // Null if the entity does not exist.
    const Location* find(Entity entity) const noexcept {
        if (entity.index >= slots_.size()) return nullptr;
        const Slot& slot = slots_[entity.index];
        return slot.generation == entity.generation && slot.location.archetype != none ? &slot.location : nullptr;
    }

    // Destroys all the entities. From the last to the first, so that the
    // indexes are given out again in order.
    void clear() noexcept {
        for (usize index = slots_.size(); index > 0; --index) {
            const Entity entity(static_cast<u32>(index - 1), slots_[index - 1].generation);
            if (find(entity) != nullptr) destroy(entity);
        }
    }

    // How many entities there are.
    usize size() const noexcept { return size_; }
};

}  // namespace ecscope::ecs
