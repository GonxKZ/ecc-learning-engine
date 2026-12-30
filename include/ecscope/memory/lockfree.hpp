#pragma once

#include <ecscope/core/log.hpp>
#include <ecscope/core/types.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

// Structures that several threads use at once without a lock around each
// operation. A thread that the system stops in the middle of one does not stop
// the others.
//
// Without a lock there are two new problems, and each structure solves one. The
// queue has to know when nobody is reading a node, to be able to delete it. The
// pool has to notice that something changed and later came back to what it was.
namespace ecscope::memory::lockfree {

// A pointer with a number that says how many times it has changed. With it, a
// comparison notices that the pointer went from A to B and back to A, which
// compare_exchange() on its own takes for "nothing has changed".
//
// Both go in 64 bits: an address of 48, which is what x86-64 and ARM64 give to a
// program unless it asks for more, and a generation of 16. The generation
// repeats after 65,536 changes, so it notices nothing if exactly so many happen
// while a thread is stopped.
template <typename T>
struct GenerationalPointer {
    static_assert(sizeof(T*) == 8, "only for pointers of 64 bits");

    static constexpr u64 POINTER_MASK = 0x0000FFFFFFFFFFFF;
    static constexpr u32 GENERATION_SHIFT = 48;

    std::atomic<u64> packed_value{0};

    GenerationalPointer() noexcept = default;
    explicit GenerationalPointer(T* ptr, u16 generation = 0) noexcept
        : packed_value(pack(ptr, generation)) {}

    static u64 pack(T* ptr, u16 generation) noexcept {
        const auto address = reinterpret_cast<std::uintptr_t>(ptr);
        assert((address & ~POINTER_MASK) == 0);
        return address | static_cast<u64>(generation) << GENERATION_SHIFT;
    }
    static std::pair<T*, u16> unpack(u64 packed) noexcept {
        // NOLINTNEXTLINE(performance-no-int-to-ptr): pack() made that number from a pointer.
        return {reinterpret_cast<T*>(packed & POINTER_MASK), static_cast<u16>(packed >> GENERATION_SHIFT)};
    }

    std::pair<T*, u16> load(std::memory_order order = std::memory_order_seq_cst) const noexcept {
        return unpack(packed_value.load(order));
    }
    void store(T* ptr, u16 generation, std::memory_order order = std::memory_order_seq_cst) noexcept {
        packed_value.store(pack(ptr, generation), order);
    }

    // As in std::atomic: if it fails, what was found is left in `expected`.
    bool compare_exchange_weak(T*& expected_ptr, u16& expected_generation, T* desired_ptr, u16 desired_generation,
                               std::memory_order success = std::memory_order_seq_cst,
                               std::memory_order failure = std::memory_order_seq_cst) noexcept {
        u64 expected = pack(expected_ptr, expected_generation);
        const bool done =
            packed_value.compare_exchange_weak(expected, pack(desired_ptr, desired_generation), success, failure);
        std::tie(expected_ptr, expected_generation) = unpack(expected);
        return done;
    }
    bool compare_exchange_strong(T*& expected_ptr, u16& expected_generation, T* desired_ptr, u16 desired_generation,
                                 std::memory_order success = std::memory_order_seq_cst,
                                 std::memory_order failure = std::memory_order_seq_cst) noexcept {
        u64 expected = pack(expected_ptr, expected_generation);
        const bool done =
            packed_value.compare_exchange_strong(expected, pack(desired_ptr, desired_generation), success, failure);
        std::tie(expected_ptr, expected_generation) = unpack(expected);
        return done;
    }
};

namespace detail {

// Decides when a node can be deleted although other threads may be reading it.
//
// Before reading a node, a thread writes its address where everyone can see it:
// that is a hazard pointer. A thread that takes a node out of the structure does
// not delete it. It keeps it, and from time to time looks at the hazard pointers
// of everyone and deletes the ones that nobody mentions.
//
// Writing the hazard pointer and reading again the place where the node was
// found have to happen in that order for all the threads, and the same goes for
// taking a node out and looking at the hazard pointers. That is what the default
// order of std::atomic, memory_order_seq_cst, gives. With a weaker one, each of
// them could miss what the other has just written.
template <typename Node>
class HazardPointers {
    struct alignas(core::CACHE_LINE_SIZE) Record {
        std::array<std::atomic<Node*>, 2> hazards{};
        std::atomic<bool> is_taken{true};
        Record* next = nullptr;
        // The nodes that wait to be deleted. Only for who has taken the record.
        Node* retired = nullptr;
        usize retired_count = 0;
    };

public:
    HazardPointers() = default;
    HazardPointers(const HazardPointers&) = delete;
    HazardPointers& operator=(const HazardPointers&) = delete;

    // Nobody can be using the structure.
    ~HazardPointers() {
        for (Record* record = records_.load(); record;) {
            while (record->retired) delete std::exchange(record->retired, record->retired->next_retired);
            delete std::exchange(record, record->next);
        }
    }

    // One operation on the structure, with its two hazard pointers.
    class Operation {
    public:
        explicit Operation(HazardPointers& all)
            : all_(all)
            , record_(*all.take_record()) {}
        ~Operation() {
            forget();
            record_.is_taken.store(false, std::memory_order_release);
        }
        Operation(const Operation&) = delete;
        Operation& operator=(const Operation&) = delete;

        // Reads a node that is not going to be deleted for as long as it was
        // still in `source` after its address was written.
        Node* protect(usize hazard, const std::atomic<Node*>& source) noexcept {
            Node* node = source.load();
            while (true) {
                record_.hazards[hazard].store(node);
                Node* const again = source.load();
                if (again == node) return node;
                node = again;
            }
        }

        // Deletes a node that is already out of the structure, now or later.
        void retire(Node* node) noexcept {
            forget();
            node->next_retired = std::exchange(record_.retired, node);
            // With twice as many nodes as hazard pointers, at least half of
            // them can be deleted.
            if (++record_.retired_count > 4 * all_.record_count_.load(std::memory_order_relaxed)) {
                all_.delete_unused(record_);
            }
        }

    private:
        void forget() noexcept {
            for (std::atomic<Node*>& hazard : record_.hazards) hazard.store(nullptr, std::memory_order_release);
        }

        HazardPointers& all_;
        Record& record_;
    };

private:
    // The records are never deleted, so the list can be read without any care.
    Record* take_record() {
        for (Record* record = records_.load(); record; record = record->next) {
            if (!record->is_taken.load(std::memory_order_relaxed) &&
                !record->is_taken.exchange(true, std::memory_order_acquire)) {
                return record;
            }
        }
        auto* const record = new Record;
        record->next = records_.load();
        while (!records_.compare_exchange_weak(record->next, record)) {
        }
        record_count_.fetch_add(1, std::memory_order_relaxed);
        return record;
    }

    void delete_unused(Record& mine) noexcept {
        for (const Record* record = records_.load(); record; record = record->next) {
            for (const std::atomic<Node*>& hazard : record->hazards) {
                // It may be the address of a node that no longer exists, so it is
                // only compared.
                const Node* const in_use = hazard.load();
                if (!in_use) continue;
                for (Node* node = mine.retired; node; node = node->next_retired) {
                    if (node == in_use) node->is_in_use = true;
                }
            }
        }

        Node* waiting = std::exchange(mine.retired, nullptr);
        mine.retired_count = 0;
        while (waiting) {
            Node* const node = std::exchange(waiting, waiting->next_retired);
            if (std::exchange(node->is_in_use, false)) {
                node->next_retired = std::exchange(mine.retired, node);
                ++mine.retired_count;
            } else {
                delete node;
            }
        }
    }

    std::atomic<Record*> records_{nullptr};
    std::atomic<usize> record_count_{0};
};

}  // namespace detail

// The queue of Michael and Scott (1996): what goes in first comes out first. It
// is a list whose first node is empty, so that adding and taking out touch
// different nodes.
//
// It owns the values. Those that nobody has taken out are destroyed with the
// queue, and if they are pointers, what they point to is left alone.
//
// Threads: any number of them can call enqueue() and try_dequeue(). Nobody can
// be using the queue when it is destroyed. The nodes come from `new`, which may
// have its own locks.
template <typename T>
class LockFreeQueue {
    static_assert(std::is_nothrow_move_constructible_v<T>,
                  "a value that cannot be moved out of the queue after leaving it would be lost");

public:
    LockFreeQueue()
        : head_(new Node)
        , tail_(head_.load()) {}
    ~LockFreeQueue() {
        for (Node* node = head_.load(); node;) delete std::exchange(node, node->next.load());
    }

    LockFreeQueue(const LockFreeQueue&) = delete;
    LockFreeQueue& operator=(const LockFreeQueue&) = delete;

    // Throws std::bad_alloc if there is no memory, and then the queue does not
    // change.
    void enqueue(T value) {
        auto node = std::make_unique<Node>();
        node->value.emplace(std::move(value));

        Operation operation(hazards_);
        while (true) {
            Node* last = operation.protect(0, tail_);
            Node* next = nullptr;
            if (last->next.compare_exchange_strong(next, node.get(), std::memory_order_acq_rel,
                                                   std::memory_order_acquire)) {
                // If this fails, another thread has already moved the tail.
                tail_.compare_exchange_strong(last, node.release());
                return;
            }
            // Another thread has added a node and has not moved the tail yet.
            tail_.compare_exchange_strong(last, next);
        }
    }

    // Empty if there is nothing in the queue. It throws std::bad_alloc, and takes
    // nothing out, if there is no memory for its hazard pointers. It only asks for
    // it when more threads than ever are using the queue at once.
    std::optional<T> try_dequeue() {
        Operation operation(hazards_);
        while (true) {
            Node* first = operation.protect(0, head_);
            Node* const next = operation.protect(1, first->next);
            // While the first node is the same, the next one is in the queue.
            if (head_.load() != first) continue;
            if (!next) return std::nullopt;

            Node* last = tail_.load();
            if (first == last) {
                // The tail never stays behind the head.
                tail_.compare_exchange_strong(last, next);
                continue;
            }
            if (head_.compare_exchange_strong(first, next)) {
                // The next node is now the empty one. Only this thread reads its
                // value, and the hazard pointer keeps it until then.
                std::optional<T> value = std::exchange(next->value, std::nullopt);
                operation.retire(first);
                return value;
            }
        }
    }

private:
    struct Node {
        std::optional<T> value;
        std::atomic<Node*> next{nullptr};
        // For HazardPointers.
        Node* next_retired = nullptr;
        bool is_in_use = false;
    };
    using Operation = typename detail::HazardPointers<Node>::Operation;

    // In different cache lines, so that who adds does not slow down who takes
    // out.
    alignas(core::CACHE_LINE_SIZE) std::atomic<Node*> head_;
    alignas(core::CACHE_LINE_SIZE) std::atomic<Node*> tail_;
    alignas(core::CACHE_LINE_SIZE) detail::HazardPointers<Node> hazards_;
};

// Gives memory for objects of one type. The free places form a list, and giving
// one is moving the head of the list to the next.
//
// While a thread is about to do that, others can take that place, take the next
// one and give the first back. The head is again the same and the next one is in
// use, so moving the head there would give the same place twice. For that reason
// the head has a number that counts its changes. It has 32 bits, and not the 16
// of a GenerationalPointer, because it goes with the number of a place and not
// with an address.
//
// The memory comes in chunks, each one twice as large as the previous one, and
// none is released before the end: a thread can read the list without asking if
// the place is still there.
//
// Threads: any number of them can allocate and deallocate, also what another one
// allocated. Only asking for a new chunk takes a lock. Nobody can be using the
// pool when it is destroyed, and the objects that are still in it are not
// destroyed.
template <typename T, usize FirstChunk = 64>
class LockFreeMemoryPool {
    static_assert(std::has_single_bit(FirstChunk) && std::bit_width(FirstChunk) <= 32,
                  "the first chunk has a power of two places, and 32 bits are enough to count them");

public:
    LockFreeMemoryPool() = default;
    ~LockFreeMemoryPool() {
        for (std::atomic<Slot*>& chunk : chunks_) delete[] chunk.load();
    }

    LockFreeMemoryPool(const LockFreeMemoryPool&) = delete;
    LockFreeMemoryPool& operator=(const LockFreeMemoryPool&) = delete;

    // Memory for one object, without building it, or null if there is no more.
    T* allocate() {
        Head head = head_.load(std::memory_order_acquire);
        while (true) {
            if (head.first == no_slot) {
                if (!grow()) return nullptr;
                head = head_.load(std::memory_order_acquire);
                continue;
            }
            Slot& slot = slot_at(head.first);
            // Another thread may have taken this place and be writing here. Then
            // the head has changed, and what is read is not used.
            const u32 next = slot.next.load(std::memory_order_relaxed);
            if (head_.compare_exchange_weak(head, {next, head.changes + 1}, std::memory_order_acquire)) {
                slot.is_in_use.store(true, std::memory_order_relaxed);
                return reinterpret_cast<T*>(slot.memory);
            }
        }
    }

    // Rejects, with an error in the log, what is not in use or is not of this
    // pool.
    void deallocate(T* ptr) {
        if (const std::optional<u32> index = stop_using(ptr)) add_to_list(*index, slot_at(*index));
    }

    // Builds an object, or returns null if there is no memory.
    template <typename... Args>
    T* construct(Args&&... args) {
        T* const place = allocate();
        if (!place) return nullptr;
        try {
            return std::construct_at(place, std::forward<Args>(args)...);
        } catch (...) {
            deallocate(place);
            throw;
        }
    }

    // Destroys an object and takes its memory back. Like deallocate(), it does
    // nothing to what is not in use.
    void destroy(T* object) {
        const std::optional<u32> index = stop_using(object);
        if (!index) return;
        std::destroy_at(object);
        add_to_list(*index, slot_at(*index));
    }

    // The places of all the chunks, in use or not.
    usize capacity() const noexcept { return capacity_.load(std::memory_order_relaxed); }

private:
    static constexpr u32 no_slot = 0xFFFFFFFF;
    // With each one twice as large as the previous one, these have all the
    // places that a u32 can count.
    static constexpr usize max_chunks = 32 - static_cast<usize>(std::countr_zero(FirstChunk));

    struct Slot {
        alignas(T) byte memory[sizeof(T)];
        std::atomic<u32> next{no_slot};
        std::atomic<bool> is_in_use{false};
    };

    // Aligned to its size. With the 4 bytes of a u32, Clang does not change it
    // with one instruction but with a function of libatomic.
    struct alignas(sizeof(u64)) Head {
        u32 first = no_slot;
        u32 changes = 0;
    };
    static_assert(std::atomic<Head>::is_always_lock_free);

    static constexpr usize size_of_chunk(usize chunk) noexcept { return FirstChunk << chunk; }
    // The places of all the chunks before it.
    static constexpr usize start_of_chunk(usize chunk) noexcept { return size_of_chunk(chunk) - FirstChunk; }

    Slot& slot_at(u32 index) const noexcept {
        const auto chunk = static_cast<usize>(std::bit_width(index / FirstChunk + 1)) - 1;
        return chunks_[chunk].load(std::memory_order_relaxed)[index - start_of_chunk(chunk)];
    }

    std::optional<u32> index_of(const T* ptr) const noexcept {
        const auto address = reinterpret_cast<std::uintptr_t>(ptr);
        for (usize chunk = 0; chunk < max_chunks; ++chunk) {
            const Slot* const slots = chunks_[chunk].load(std::memory_order_acquire);
            if (!slots) break;
            const usize offset = address - reinterpret_cast<std::uintptr_t>(slots);
            if (offset % sizeof(Slot) == 0 && offset / sizeof(Slot) < size_of_chunk(chunk)) {
                return static_cast<u32>(start_of_chunk(chunk) + offset / sizeof(Slot));
            }
        }
        return std::nullopt;
    }

    // Returns which place it is, if it was in use until now. It is not in the
    // list yet, so nobody else can take it.
    std::optional<u32> stop_using(const T* ptr) {
        if (!ptr) return std::nullopt;
        const std::optional<u32> index = index_of(ptr);
        if (!index) {
            LOG_ERROR("Lock-free pool: {} is not one of its places", static_cast<const void*>(ptr));
            return std::nullopt;
        }
        if (!slot_at(*index).is_in_use.exchange(false, std::memory_order_relaxed)) {
            LOG_ERROR("Lock-free pool: {} is already free", static_cast<const void*>(ptr));
            return std::nullopt;
        }
        return index;
    }

    // The list goes from `first` to `last`, which are already linked.
    void add_to_list(u32 first, Slot& last) noexcept {
        Head head = head_.load(std::memory_order_relaxed);
        do {
            last.next.store(head.first, std::memory_order_relaxed);
        } while (!head_.compare_exchange_weak(head, {first, head.changes + 1}, std::memory_order_release,
                                              std::memory_order_relaxed));
    }

    // Returns whether there may be free places again.
    bool grow() {
        const std::lock_guard lock(growing_);
        // Another thread may have done it while this one was waiting.
        if (head_.load(std::memory_order_relaxed).first != no_slot) return true;

        usize chunk = 0;
        while (chunk < max_chunks && chunks_[chunk].load(std::memory_order_relaxed)) ++chunk;
        if (chunk == max_chunks) return false;
        const usize size = size_of_chunk(chunk);
        const auto first = static_cast<u32>(start_of_chunk(chunk));
        auto* const slots = new (std::nothrow) Slot[size];
        if (!slots) return false;

        for (usize i = 0; i + 1 < size; ++i) {
            slots[i].next.store(first + static_cast<u32>(i) + 1, std::memory_order_relaxed);
        }
        chunks_[chunk].store(slots, std::memory_order_release);
        capacity_.fetch_add(size, std::memory_order_relaxed);
        add_to_list(first, slots[size - 1]);
        return true;
    }

    // Every operation changes the head and reads the chunks, so they are in
    // different cache lines. The other two only change when the pool grows.
    alignas(core::CACHE_LINE_SIZE) std::atomic<Head> head_{Head{}};
    std::atomic<usize> capacity_{0};
    std::mutex growing_;
    alignas(core::CACHE_LINE_SIZE) std::array<std::atomic<Slot*>, max_chunks> chunks_{};
};

}  // namespace ecscope::memory::lockfree
