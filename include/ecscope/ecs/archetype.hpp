#pragma once

#include <ecscope/core/id.hpp>
#include <ecscope/core/types.hpp>
#include <ecscope/ecs/component.hpp>
#include <ecscope/ecs/entity.hpp>
#include <ecscope/ecs/signature.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory_resource>
#include <new>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace ecscope::ecs {

// The components of one type in an archetype, one after another in memory. It
// does not know the type, only its size and its alignment, and components are
// trivially copyable, so they are moved as bytes.
class ComponentArray {
private:
    ComponentInfo type_;
    std::pmr::memory_resource* memory_;
    std::byte* data_ = nullptr;
    usize capacity_ = 0;
    // The block that it had before growing, until free_old_block()
    std::byte* old_data_ = nullptr;
    usize old_capacity_ = 0;

public:
    ComponentArray(const ComponentInfo& type, std::pmr::memory_resource* memory) noexcept
        : type_(type)
        , memory_(memory) {}

    ~ComponentArray() {
        free_old_block();
        if (data_ != nullptr) memory_->deallocate(data_, capacity_ * type_.size, type_.alignment);
    }

    ComponentArray(ComponentArray&& other) noexcept
        : type_(other.type_)
        , memory_(other.memory_)
        , data_(std::exchange(other.data_, nullptr))
        , capacity_(std::exchange(other.capacity_, 0))
        , old_data_(std::exchange(other.old_data_, nullptr))
        , old_capacity_(std::exchange(other.old_capacity_, 0)) {}

    ComponentArray(const ComponentArray&) = delete;
    ComponentArray& operator=(const ComponentArray&) = delete;
    ComponentArray& operator=(ComponentArray&&) = delete;

    const ComponentInfo& type() const noexcept { return type_; }
    std::byte* data() const noexcept { return data_; }
    std::byte* at(usize row) const noexcept { return data_ + row * type_.size; }

    // Makes room for one component after the first `rows`. If there is no
    // memory it throws and stays as it was.
    void make_room(usize rows) {
        if (rows < capacity_) return;

        // It starts with 1 KB, or with one component if they are larger, and
        // doubles. That way adding n components copies fewer than 2n.
        const usize capacity = std::max(capacity_ * 2, std::max<usize>(1, 1024 / type_.size));
        if (capacity > std::numeric_limits<std::ptrdiff_t>::max() / type_.size) throw std::bad_array_new_length();

        auto* data = static_cast<std::byte*>(memory_->allocate(capacity * type_.size, type_.alignment));
        if (rows > 0) std::memcpy(data, data_, rows * type_.size);
        free_old_block();
        old_data_ = std::exchange(data_, data);
        old_capacity_ = std::exchange(capacity_, capacity);
    }

    void free_old_block() noexcept {
        if (old_data_ == nullptr) return;
        memory_->deallocate(old_data_, old_capacity_ * type_.size, type_.alignment);
        old_data_ = nullptr;
    }
};

// A table with the entities that have the same components: a row for each
// entity, a ComponentArray for each type. Only the registry changes it.
class Archetype {
private:
    friend class Registry;

    ComponentSignature signature_;
    std::pmr::vector<Entity> entities_;
    // The list that it had before growing, until the change ends
    std::optional<std::pmr::vector<Entity>> old_entities_;
    std::pmr::vector<ComponentArray> arrays_;
    // Where in arrays_ is each type, if the signature has it
    std::array<u8, MAX_COMPONENTS> array_of_{};

public:
    Archetype(const ComponentSignature& signature, std::span<const ComponentInfo> types,
              std::pmr::memory_resource* memory)
        : signature_(signature)
        , entities_(memory)
        , arrays_(memory) {
        static_assert(MAX_COMPONENTS - 1 <= std::numeric_limits<u8>::max());
        arrays_.reserve(types.size());
        for (const ComponentInfo& type : types) {
            array_of_[type.id.value()] = static_cast<u8>(arrays_.size());
            arrays_.emplace_back(type, memory);
        }
    }

    const ComponentSignature& signature() const noexcept { return signature_; }
    usize entity_count() const noexcept { return entities_.size(); }
    bool empty() const noexcept { return entities_.empty(); }

    // The entity of each row. The order changes when one is destroyed or gets
    // or loses a component, because the last one takes its place.
    std::span<const Entity> entities() const noexcept { return entities_; }

    template <Component T>
    bool has_component() const noexcept {
        return signature_.has<T>();
    }

    // The components of type T, one for each row, or null if the archetype
    // does not have them. As in std::span, const is for the table: the
    // components can be written.
    template <Component T>
    T* components() const noexcept {
        const ComponentArray* array = find_array(component_id<T>());
        return array != nullptr ? reinterpret_cast<T*>(array->data()) : nullptr;
    }

    // The component of a row, or null as well
    template <Component T>
    T* component(usize row) const noexcept {
        T* first = components<T>();
        return first != nullptr ? first + row : nullptr;
    }
    void* component(core::ComponentID id, usize row) const noexcept {
        const ComponentArray* array = find_array(id);
        return array != nullptr ? array->at(row) : nullptr;
    }

    std::span<const ComponentArray> component_arrays() const noexcept { return arrays_; }

private:
    const ComponentArray* find_array(core::ComponentID id) const noexcept {
        return signature_.has(id) ? &arrays_[array_of_[id.value()]] : nullptr;
    }

    // Frees at the end of its scope the blocks that the table outgrows in it.
    // The component to add may be a reference into one of them, also into the
    // list of entities: an Entity can be a component.
    class OldBlocks {
    private:
        Archetype& archetype_;

    public:
        explicit OldBlocks(Archetype& archetype) noexcept
            : archetype_(archetype) {}
        ~OldBlocks() {
            archetype_.old_entities_.reset();
            for (ComponentArray& array : archetype_.arrays_) array.free_old_block();
        }
        OldBlocks(const OldBlocks&) = delete;
        OldBlocks& operator=(const OldBlocks&) = delete;
    };

    // Makes room for one more row. Nothing else can fail when adding one.
    void make_room() {
        if (entities_.size() == entities_.capacity()) {
            std::pmr::vector<Entity> larger(entities_.get_allocator());
            larger.reserve(std::max<usize>(16, entities_.size() * 2));
            larger.assign(entities_.begin(), entities_.end());
            old_entities_.emplace(std::exchange(entities_, std::move(larger)));
        }
        for (ComponentArray& array : arrays_) array.make_room(entities_.size());
    }

    // The components of the new row, the last one, have no value yet.
    void add_row(Entity entity) noexcept { entities_.push_back(entity); }

    template <Component T>
    void write(u32 row, const T& component) noexcept {
        std::memcpy(this->component(component_id<T>(), row), &component, sizeof(T));
    }

    // Copies the components that both archetypes have
    void copy_row(u32 row, const Archetype& from, u32 from_row) noexcept {
        for (const ComponentArray& array : arrays_) {
            const void* component = from.component(array.type().id, from_row);
            if (component != nullptr) std::memcpy(array.at(row), component, array.type().size);
        }
    }

    // Puts the last row in the place of this one
    void remove_row(u32 row) noexcept {
        const usize last = entities_.size() - 1;
        if (row != last) {
            for (const ComponentArray& array : arrays_) std::memcpy(array.at(row), array.at(last), array.type().size);
            entities_[row] = entities_[last];
        }
        entities_.pop_back();
    }
};

}  // namespace ecscope::ecs
