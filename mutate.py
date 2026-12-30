"""All the mistakes in one program: each one is off unless the variable MUTANT has its number.

    mutate.py write <clean copy> <copy that is compiled>
    mutate.py run <program> <seconds> <number>...
    mutate.py count <program> <times> <test>...
"""
import os
import re
import subprocess
import sys
import time
from pathlib import Path

P, PH = "src/memory/pool.cpp", "include/ecscope/memory/pool.hpp"
A = "src/memory/arena.cpp"
T = "src/memory/memory_tracker.cpp"
L = "include/ecscope/memory/lockfree.hpp"
R = "src/memory/pmr.cpp"
POOL, ARENA, TRACKER, LOCKFREE, PMR = "Pool*:Scoped*:Used*", "Arena*:Scoped*:MemoryGuide*:Used*", "Tracker*:Used*", "LockFree*:Hazard*:Generational*", "Pmr*:*MemoryResource*:*Resource*"

# number: (name, tests, file, old, new)
MISTAKES = {
    1: ("pool: a block that comes back twice", POOL, P, "    if (!chunk->in_use[index]) {\n", "    if (!mutant::is(1) && !chunk->in_use[index]) {\n"),
    2: ("pool: a chunk that is released stays in the list", POOL, P,
        "    std::erase_if(state_.with_room, [](const Chunk* chunk) { return chunk->can_be_freed(); });\n",
        "    if (!mutant::is(2)) std::erase_if(state_.with_room, [](const Chunk* chunk) { return chunk->can_be_freed(); });\n"),
    3: ("pool: a full chunk does not have room again", POOL, P, "    if (chunk->used-- == chunk->block_count) state_.with_room.push_back(chunk);\n",
        "    if (chunk->used-- == chunk->block_count && !mutant::is(3)) state_.with_room.push_back(chunk);\n"),
    5: ("pool: stats() without the lock", POOL, P, "PoolStats PoolAllocator::stats() const {\n    const auto held = lock();\n",
        "PoolStats PoolAllocator::stats() const {\n    const auto held = mutant::is(5) ? std::unique_lock(mutex_, std::defer_lock) : lock();\n"),
    6: ("pool: a reset does not count what comes back", POOL, P, "    state_.stats.total_deallocations += state_.stats.total_allocated;\n",
        "    if (!mutant::is(6)) state_.stats.total_deallocations += state_.stats.total_allocated;\n"),
    7: ("pool: no room for the list of chunks before adding one", POOL, P, "    state_.with_room.reserve(state_.chunks.size() + 1);\n",
        "    if (!mutant::is(7)) state_.with_room.reserve(state_.chunks.size() + 1);\n"),
    8: ("pool: the peak goes down", POOL, P, "    stats.peak_allocated = std::max(stats.peak_allocated, stats.total_allocated);\n",
        "    stats.peak_allocated = mutant::is(8) ? stats.total_allocated : std::max(stats.peak_allocated, stats.total_allocated);\n"),
    9: ("pool: the record of a block stays after it comes back", POOL, P, "    if (!chunk->records.empty()) chunk->records[index] = {};\n",
        "    if (!mutant::is(9) && !chunk->records.empty()) chunk->records[index] = {};\n"),
    10: ("pool: a moved pool is not in the list", POOL, P, "    : state_(std::exchange(other.state_, {})) {\n    add_to_list(this);\n",
         "    : state_(std::exchange(other.state_, {})) {\n    if (!mutant::is(10)) add_to_list(this);\n"),
    11: ("pool: shrinking releases the first chunk", POOL, PH, "return used == 0 && !initial;", "return used == 0 && (mutant::is(11) || !initial);"),
    12: ("pool: ScopedPool destroys from the first to the last", POOL, PH,
         "        for (auto object = objects_.rbegin(); object != objects_.rend(); ++object) pool_.destroy(*object);\n",
         "        if (mutant::is(12)) {\n            for (T* object : objects_) pool_.destroy(object);\n            return;\n        }\n"
         "        for (auto object = objects_.rbegin(); object != objects_.rend(); ++object) pool_.destroy(*object);\n"),
    13: ("pool: destroy() destroys what is not in use", POOL, PH, "if (is_allocated(object)) std::destroy_at(object);", "if (mutant::is(13) || is_allocated(object)) std::destroy_at(object);"),
    14: ("pool: owns the address after its last block", POOL, P, "if (offset % block_size != 0 || index >= chunk.block_count) return {};",
         "if ((!mutant::is(4) && offset % block_size != 0) || (mutant::is(14) ? index > chunk.block_count : index >= chunk.block_count)) return {};"),
    # Written by the one before.
    4: ("pool: an address in the middle of a block", POOL, "", "", ""),
    15: ("pool: allocate() without the lock", POOL, P,
         "void* PoolAllocator::allocate_debug(const char* category, const char* file, int line, const char* function) {\n    const auto held = lock();\n",
         "void* PoolAllocator::allocate_debug(const char* category, const char* file, int line, const char* function) {\n"
         "    const auto held = mutant::is(15) ? std::unique_lock(mutex_, std::defer_lock) : lock();\n"),
    16: ("pool: allocate<T>() ignores the alignment", POOL, P, "if (size <= block_size() && alignment <= this->alignment()) return true;",
         "if (size <= block_size() && (mutant::is(16) || alignment <= this->alignment())) return true;"),
    17: ("pool: the block of an object that could not be built is lost", POOL, PH, "            deallocate(place);\n            throw;\n",
         "            if (!mutant::is(17)) deallocate(place);\n            throw;\n"),
    18: ("pool: one chunk more than allowed", POOL, P, "state_.chunks.size() >= state_.max_chunks", "state_.chunks.size() >= state_.max_chunks + (mutant::is(18) ? 1 : 0)"),
    19: ("pool: the fill after giving a block back", POOL, P, "    if (state_.debug_fill) std::fill_n(static_cast<byte*>(ptr), block_size, state_.free_pattern);\n",
         "    if (state_.debug_fill && !mutant::is(19)) std::fill_n(static_cast<byte*>(ptr), block_size, state_.free_pattern);\n"),
    20: ("arena: adds the size and the padding", ARENA, A, "if (padding > available || size > available - padding) return std::nullopt;",
         "if (mutant::is(20) ? size + padding > available : padding > available || size > available - padding) return std::nullopt;"),
    21: ("arena: a checkpoint from before a reset", ARENA, A, "if (checkpoint.resets != state_.resets || checkpoint.offset > used_size()) return;",
         "if ((!mutant::is(21) && checkpoint.resets != state_.resets) || checkpoint.offset > used_size()) return;"),
    22: ("arena: the alignment is 16 bytes away", ARENA, A, "reinterpret_cast<std::uintptr_t>(next) & (alignment - 1);",
         "(reinterpret_cast<std::uintptr_t>(next) + (mutant::is(22) ? 16 : 0)) & (alignment - 1);"),
    23: ("arena: the records stay after a checkpoint", ARENA, A, "    while (!state_.records.empty() && state_.records.back().ptr >= first) state_.records.pop_back();\n",
         "    while (!mutant::is(23) && !state_.records.empty() && state_.records.back().ptr >= first) state_.records.pop_back();\n"),
    24: ("arena: the padding stays after a checkpoint", ARENA, A, "    state_.stats.wasted_bytes = checkpoint.wasted_bytes;\n", "    if (!mutant::is(24)) state_.stats.wasted_bytes = checkpoint.wasted_bytes;\n"),
    25: ("arena: the count stays after a checkpoint", ARENA, A, "    state_.stats.active_allocations = checkpoint.active_allocations;\n",
         "    if (!mutant::is(25)) state_.stats.active_allocations = checkpoint.active_allocations;\n"),
    26: ("arena: owns the address after its last byte", ARENA, A, "before(ptr, memory + total_size());", "(mutant::is(26) ? !before(memory + total_size(), ptr) : before(ptr, memory + total_size()));"),
    27: ("arena: the fill after releasing", ARENA, A, "    if (state_.debug_fill) std::fill_n(first, used_size() - offset, state_.free_pattern);\n",
         "    if (state_.debug_fill && !mutant::is(27)) std::fill_n(first, used_size() - offset, state_.free_pattern);\n"),
    28: ("arena: the first gap of the layout", ARENA, A, "        add_unused_until(offset, \"Gap\");\n", "        if (!mutant::is(28)) add_unused_until(offset, \"Gap\");\n"),
    30: ("tracker: what is released can still be found by its address", TRACKER, T, "        by_address.erase(static_cast<const byte*>(info.address));\n",
         "        if (!mutant::is(30)) by_address.erase(static_cast<const byte*>(info.address));\n"),
    31: ("tracker: the padding of what is released stays", TRACKER, T, "    stats.alignment_waste -= info.actual_size - info.size;\n",
         "    if (!mutant::is(31)) stats.alignment_waste -= info.actual_size - info.size;\n"),
    32: ("tracker: an access without the lock", TRACKER, T, "    const std::lock_guard lock(state.mutex);\n    // The first one",
         "    std::unique_lock lock(state.mutex, std::defer_lock);\n    if (!mutant::is(32)) lock.lock();\n    // The first one"),
    33: ("tracker: the previous allocation of an address is not counted as released", TRACKER, T, "previous != state.alive.end()) state.remove(previous, now);\n",
         "previous != state.alive.end() && !mutant::is(33)) state.remove(previous, now);\n"),
    34: ("tracker: an access goes through all of them", TRACKER, T, "    const auto next = state.by_address.upper_bound(static_cast<const byte*>(address));\n",
         "    auto next = state.by_address.upper_bound(static_cast<const byte*>(address));\n    if (mutant::is(34)) {\n        next = state.by_address.begin();\n"
         "        while (next != state.by_address.end() && next->first <= static_cast<const byte*>(address)) ++next;\n    }\n"),
    35: ("tracker: does not copy the names", TRACKER, T, "        info.allocator_name = state.keep(allocator_name);\n",
         "        info.allocator_name = mutant::is(35) ? allocator_name : state.keep(allocator_name);\n"),
    36: ("tracker: goes on after shutdown()", TRACKER, T, "is_open = config.enable_tracking && !is_shut_down;", "is_open = config.enable_tracking && (mutant::is(36) || !is_shut_down);"),
    37: ("tracker: tracks what it allocates for itself", TRACKER, T, "|| NotTracking::is_active()) return;\n\n    const NotTracking guard;\n    CallStack stack;",
         "|| (!mutant::is(37) && NotTracking::is_active())) return;\n\n    const NotTracking guard;\n    CallStack stack;"),
    38: ("tracker: its own functions in the call stacks", TRACKER, T, "    const auto first = std::ranges::find(frames, caller);\n",
         "    const auto first = mutant::is(38) ? frames.begin() : std::ranges::find(frames, caller);\n"),
    39: ("tracker: nothing cools down", TRACKER, T, "return heat * std::pow(heat_after_a_second, now - info.last_access_time);",
         "return mutant::is(39) ? heat : heat * std::pow(heat_after_a_second, now - info.last_access_time);"),
    40: ("tracker: the prediction forgets how long it took", TRACKER, T, "change / elapsed * seconds_ahead;", "change / (mutant::is(40) ? 1.0 : elapsed) * seconds_ahead;"),
    41: ("tracker: the age of a leak does not matter", TRACKER, T, "return !one.is_intentional_leak && now - one.allocation_time >= min_age;",
         "return !one.is_intentional_leak && (mutant::is(41) || now - one.allocation_time >= min_age);"),
    42: ("tracker: the sampling follows all after the first", TRACKER, T, "        sampling_credit -= 1.0;\n", "        if (!mutant::is(42)) sampling_credit -= 1.0;\n"),
    43: ("tracker: one more than the limit", TRACKER, T, "alive.size() >= config.max_tracked_allocations ||", "alive.size() >= config.max_tracked_allocations + (mutant::is(43) ? 1 : 0) ||"),
    44: ("tracker: the peak of a slot in which something is released", TRACKER, T, "std::max(slot.peak_usage, stats.total.current_allocated + info.actual_size);",
         "std::max(slot.peak_usage, stats.total.current_allocated + (mutant::is(44) ? 0 : info.actual_size));"),
    45: ("tracker: a reset forgets the bytes of each place", TRACKER, T, "            kept.bytes += record.info.actual_size;\n", "            if (!mutant::is(45)) kept.bytes += record.info.actual_size;\n"),
    46: ("tracker: heat without limit", TRACKER, T, "record.heat = std::min(1.0, record.heat_at(now) + heat_of_an_access);",
         "record.heat = std::min(mutant::is(46) ? 1000.0 : 1.0, record.heat_at(now) + heat_of_an_access);"),
    47: ("tracker: its releases are not followed while it is disabled", TRACKER, T, "    if (!address || !state.knows_something || NotTracking::is_active()) return;\n",
         "    if (!address || !state.knows_something || NotTracking::is_active() || (mutant::is(47) && !state.is_open)) return;\n"),
    50: ("queue: reads the next node without a hazard pointer", LOCKFREE, L, "Node* const next = operation.protect(1, first->next);",
         "Node* const next = mutant::is(50) ? first->next.load() : operation.protect(1, first->next);"),
    51: ("queue: does not look again at the first node", LOCKFREE, L, "            if (head_.load() != first) continue;\n", "            if (!mutant::is(51) && head_.load() != first) continue;\n"),
    52: ("queue: deletes a node at once", LOCKFREE, L, "                operation.retire(first);\n",
         "                if (mutant::is(52)) delete first;\n                else operation.retire(first);\n"),
    53: ("queue: reads the first node without a hazard pointer", LOCKFREE, L, "            Node* first = operation.protect(0, head_);\n",
         "            Node* first = mutant::is(53) ? head_.load() : operation.protect(0, head_);\n"),
    54: ("queue: the head passes the tail", LOCKFREE, L, "            if (first == last) {\n                // The tail never", "            if (!mutant::is(54) && first == last) {\n                // The tail never"),
    55: ("queue: a hazard pointer is written with a weaker order", LOCKFREE, L, "                record_.hazards[hazard].store(node);\n",
         "                if (mutant::is(55)) record_.hazards[hazard].store(node, std::memory_order_relaxed);\n                else record_.hazards[hazard].store(node);\n"),
    56: ("pool without locks: allocate() does not count the change", LOCKFREE, L, "{next, head.changes + 1}", "{next, head.changes + (mutant::is(56) || mutant::is(57) ? 0u : 1u)}"),
    57: ("pool without locks: nothing counts the changes", LOCKFREE, L, "{first, head.changes + 1}", "{first, head.changes + (mutant::is(57) ? 0u : 1u)}"),
    58: ("pool without locks: a place comes back with a weaker order", LOCKFREE, L,
         "        } while (!head_.compare_exchange_weak(head, {first, head.changes + (mutant::is(57) ? 0u : 1u)}, std::memory_order_release,\n"
         "                                              std::memory_order_relaxed));\n",
         "        } while (mutant::is(58) ? !head_.compare_exchange_weak(head, {first, head.changes + 1u}, std::memory_order_relaxed, std::memory_order_relaxed)\n"
         "                                : !head_.compare_exchange_weak(head, {first, head.changes + (mutant::is(57) ? 0u : 1u)}, std::memory_order_release,\n"
         "                                              std::memory_order_relaxed));\n"),
    59: ("pool without locks: takes back what is already free", LOCKFREE, L, "if (!slot_at(*index).is_in_use.exchange(false, std::memory_order_relaxed)) {",
         "if (!mutant::is(59) && !slot_at(*index).is_in_use.exchange(false, std::memory_order_relaxed)) {"),
    60: ("queue: a value arrives with a weaker order", LOCKFREE, L,
         "            if (last->next.compare_exchange_strong(next, node.get(), std::memory_order_acq_rel,\n                                                   std::memory_order_acquire)) {\n",
         "            if (mutant::is(60) ? last->next.compare_exchange_strong(next, node.get(), std::memory_order_relaxed, std::memory_order_relaxed)\n"
         "                               : last->next.compare_exchange_strong(next, node.get(), std::memory_order_acq_rel,\n                                                   std::memory_order_acquire)) {\n"),
    61: ("queue: a hazard pointer goes with a weaker order", LOCKFREE, L,
         "            for (std::atomic<Node*>& hazard : record_.hazards) hazard.store(nullptr, std::memory_order_release);\n",
         "            for (std::atomic<Node*>& hazard : record_.hazards) {\n                if (mutant::is(61)) hazard.store(nullptr, std::memory_order_relaxed);\n"
         "                else hazard.store(nullptr, std::memory_order_release);\n            }\n"),
    62: ("queue: a record comes back with a weaker order", LOCKFREE, L, "            record_.is_taken.store(false, std::memory_order_release);\n",
         "            if (mutant::is(62)) record_.is_taken.store(false, std::memory_order_relaxed);\n            else record_.is_taken.store(false, std::memory_order_release);\n"),
    63: ("queue: what waits is not deleted at the end", LOCKFREE, L, "            while (record->retired) delete std::exchange(record->retired, record->retired->next_retired);\n",
         "            while (!mutant::is(63) && record->retired) delete std::exchange(record->retired, record->retired->next_retired);\n"),
    64: ("pool without locks: the place of an object that could not be built is lost", LOCKFREE, L, "            deallocate(place);\n            throw;\n",
         "            if (!mutant::is(64)) deallocate(place);\n            throw;\n"),
    65: ("pool without locks: asks for a chunk without looking again", LOCKFREE, L, "        if (head_.load(std::memory_order_relaxed).first != no_slot) return true;\n",
         "        if (!mutant::is(65) && head_.load(std::memory_order_relaxed).first != no_slot) return true;\n"),
    70: ("pmr: ignores the alignment", PMR, R, "return bytes <= pool_.block_size() && alignment <= pool_.alignment();", "return bytes <= pool_.block_size() && (mutant::is(70) || alignment <= pool_.alignment());"),
    71: ("pmr: two different arenas are the same", PMR, R, "return same_type && &same_type->arena_ == &arena_;", "return same_type && (mutant::is(71) || &same_type->arena_ == &arena_);"),
    72: ("pmr: returns null when there is no room", PMR, R, "    void* const block = pool_.allocate();\n    if (!block) throw std::bad_alloc();\n",
         "    void* const block = pool_.allocate();\n    if (!block && !mutant::is(72)) throw std::bad_alloc();\n"),
    73: ("pmr: gives to the pool what is not of the pool", PMR, R, "    if (fits_in_a_block(bytes, alignment)) {\n        pool_.deallocate(ptr);",
         "    if (mutant::is(73) ? pool_.owns(ptr) || fits_in_a_block(bytes, 1) : fits_in_a_block(bytes, alignment)) {\n        pool_.deallocate(ptr);"),
    48: ("tracker: an address that is given again while it is disabled", TRACKER, T, "!(state.is_open || state.knows_something)", "!(state.is_open || (!mutant::is(48) && state.knows_something))"),
    49: ("tracker: changes its settings before it has the memory", TRACKER, T, "        decltype(by_address) in_order;\n",
         "        if (mutant::is(49)) config = next;\n        decltype(by_address) in_order;\n"),
    66: ("tracker: each access heats the half", TRACKER, T, "constexpr f64 heat_of_an_access = 0.1;", "const f64 heat_of_an_access = mutant::is(66) ? 0.05 : 0.1;"),
    67: ("tracker: each access heats twice as much", TRACKER, T, "record.heat_at(now) + heat_of_an_access)", "record.heat_at(now) + heat_of_an_access * (mutant::is(67) ? 2.0 : 1.0))"),
}
HEADER = """#pragma once
#include <cstdlib>
namespace mutant {
inline const int number = [] { const char* const text = std::getenv("MUTANT"); return text ? std::atoi(text) : 0; }();
inline bool is(int one) noexcept { return number == one; }
}  // namespace mutant
"""


def write(clean: Path, copy: Path) -> None:
    (copy / "include/ecscope/memory/mutant.hpp").write_text(HEADER)
    for file in (P, PH, A, T, L, R):
        text = (clean / file).read_text()
        for number, (name, _, where, old, new) in MISTAKES.items():
            if where != file:
                continue
            if text.count(old) != 1:
                raise SystemExit(f"{number} {name}: its text is {text.count(old)} times in {file}")
            text = text.replace(old, new)
        include = "#include <ecscope/memory/mutant.hpp>\n"
        text = text.replace("#pragma once\n", "#pragma once\n" + include, 1) if file.endswith(".hpp") else include + text
        (copy / file).write_text(text)
    print(len(MISTAKES), "mistakes written")


def run(program: str, limit: int, chosen: list[str]) -> None:
    for number, (name, tests, *_) in MISTAKES.items():
        if chosen and str(number) not in chosen:
            continue
        started = time.monotonic()
        try:
            done = subprocess.run([program, f"--gtest_filter={tests}", "--gtest_brief=1", "--gtest_color=no"], capture_output=True, text=True,
                                  errors="replace", timeout=limit, env={**os.environ, "MUTANT": str(number)})
            text = done.stdout + done.stderr
            failed = sorted(set(re.findall(r"^\[  FAILED  \] ([\w./]+)", text, flags=re.M)))
            sanitizer = re.findall(r"^(?:SUMMARY: .*|.*runtime error: .*|WARNING: ThreadSanitizer.*)$", text, flags=re.M)[:1]
            verdict = "NOTICED" if done.returncode else "NOT NOTICED"
            detail = "" if not done.returncode else ", ".join(failed)[:260] or re.sub(r"/\S*/", "", " ".join(sanitizer))[:200] or f"exit {done.returncode}: {text[-200:]!r}"
        except subprocess.TimeoutExpired:
            verdict, detail = "NOTICED", f"it does not end in {limit} s"
        print(f"{number:3} {verdict:11} {name} | {detail} ({time.monotonic() - started:.0f} s)", flush=True)


def count(program: str, times: int, tests: list[str]) -> None:
    """How often each test notices that the counter of the pool without locks is missing."""
    for test in tests:
        for mutant in ("57", "56", "0"):
            started, failures = time.monotonic(), 0
            for _ in range(times):
                done = subprocess.run([program, f"--gtest_filter={test}", "--gtest_brief=1"], capture_output=True, timeout=300,
                                      env={**os.environ, "MUTANT": mutant})
                failures += done.returncode != 0
            each = (time.monotonic() - started) / times
            print(f"COUNT {test} with {MISTAKES[int(mutant)][0] if mutant != '0' else 'nothing'}: fails {failures} of {times}, {each:.2f} s each", flush=True)


if sys.argv[1] == "write":
    write(Path(sys.argv[2]), Path(sys.argv[3]))
elif sys.argv[1] == "count":
    count(sys.argv[2], int(sys.argv[3]), sys.argv[4:])
elif sys.argv[1] == "run":
    run(sys.argv[2], int(sys.argv[3]), sys.argv[4:])
else:
    for number, (name, *_) in MISTAKES.items():
        print(number, name)
